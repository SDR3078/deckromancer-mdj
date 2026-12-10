

# ======================= MDJ instrumentation v2 (FINDINGS Addendum 58) =======================
# Appended to the stock rc.local; every line above this block is stock, byte for byte.
#
# One background job, started at boot only ("rc.local start", never "stop" at shutdown), that
#   1. only READS (/proc/mounts every 3 s) until a USB stick is mounted read-write from a /dev/sd* device and has a
#      folder MDJ_DEBUG in its root (any case on FAT). /tmp/0 and /tmp/1 exist in RAM before any stick is there (the
#      stock app makes them at start): a directory is never taken for a stick, only a /proc/mounts entry is;
#   2. writes ONE report into a new folder MDJ_DEBUG/<n>/ on that stick (n = 1, 2, 3...: earlier reports are kept),
#      once per boot, most important first, with a sync after each group; DONE.txt is the last file; then it ends.
#      Before every step it checks that the folder is still the one it made (report.id): a pulled or swapped stick
#      ends the report instead of writing into another stick's folder;
#   3. writes nowhere else, with two kernel-side exceptions: kobs-ng extract keeps a temporary copy of the stream in
#      /tmp (RAM) while it runs -- gated on free RAM measured after `echo 1 > /proc/sys/vm/drop_caches` (forget clean
#      cached file pages; nothing persistent), else the box's own page cache from reading the stick hides the RAM
#      that is really free; and each `sync` also makes a mounted UBIFS (the stock app's settings) commit, as any sync
#      on this kernel does -- so the job syncs only six times.
# It cannot block the boot (rcS runs rc.local as a child; this job is backgrounded with stdin/stdout/stderr detached)
# and never stops, signals or waits for the stock app. On the unit it only reads: /proc and /sys files, regutil with
# exactly ONE argument (one argument = read; two would write), `kobs-ng dump` and `kobs-ng extract` (read-only paths
# of this kobs-ng: Addendum 44), and `cat /dev/mtd0` (the boot partition, read through the normal ECC path).
# Stock BusyBox 1.15: 63 applets, no $(( )), and no special built-in (`:`, set, shift, exec...) is ever given a
# redirection or an argument that can fail.
if [ "x$1" = "xstart" ] || [ "x$1" = "x" ]; then
(
  cd /
  PATH=/bin:/sbin:/usr/bin:/usr/sbin
  V="mdj_instrument v2 (FINDINGS Addendum 58)"
  NEED_RAM_KB=20480          # kobs-ng extract: MemFree (after drop_caches) before it runs; its /tmp copy is ~11.4 MiB
  NEED_STICK_EXTRACT_KB=65536
  NEED_STICK_DUMP_KB=262144  # the boot partition (< 128 MiB; 100 MiB on the unit's 6.10 kernel) + room

  up() { u=""; read u _r < /proc/uptime; echo "$u"; }
  memfree() { mf=""; while read k v _u; do [ "$k" = "MemFree:" ] && mf="$v"; done < /proc/meminfo; echo "$mf"; }
  # free kB on the stick (the "Available" column; a long device name wraps onto its own line in BusyBox df)
  avail() { df -k "$1" 2>/dev/null | { av=""; while read f1 f2 f3 f4 f5 f6; do case "$f4" in *%) av="$f3" ;; *) av="$f4" ;; esac; done; echo "$av"; }; }
  ge() { [ -n "$1" ] && [ "$1" -ge "$2" ] 2>/dev/null; }
  kobs_running() { pidof kobs-ng > /dev/null 2>&1; }

  # a mounted stick for the report: /dev/sd*, mounted rw, MDJ_DEBUG in its root, not given up on while mounted
  find_stick() {
    S=""; SL=""; MOUNTED=""
    while read dev mnt fs opts _r; do
      case "$dev" in /dev/sd*) ;; *) continue ;; esac
      MOUNTED="$MOUNTED $mnt"
      [ -n "$S" ] && continue
      case "$opts" in rw|rw,*) ;; *) continue ;; esac
      case " $TRIED " in *" $mnt "*) continue ;; esac
      [ -d "$mnt/MDJ_DEBUG" ] || continue
      S="$mnt"; SL="$dev $mnt $fs $opts"
    done < /proc/mounts
    # forget a given-up mount point once it is unmounted: the next stick there gets its chance
    keep=""; for t in $TRIED; do case " $MOUNTED " in *" $t "*) keep="$keep $t" ;; esac; done; TRIED="$keep"
    [ -n "$S" ]
  }

  # still the folder this job made (report.id)? if the stick was pulled or swapped: stop, write nothing more
  ours() { x=""; read x < "$D/report.id" 2>/dev/null; [ "x$x" = "x$ID" ] || exit 0; }
  log() { ours; echo "[`up`] $*" >> "$D/report.txt" 2>/dev/null; }
  # register read: regutil with exactly one argument (8 hex digits, no 0x) = read
  rr() { printf "%-22s " "$1"; /usr/bin/regutil "$2" 2>&1; }
  # kobs-ng's extract needs RAM for its /tmp copy: measure what is free once clean cache is dropped
  # (the step before has just synced, so the cache it drops is clean)
  ram_for_extract() { echo 1 > /proc/sys/vm/drop_caches 2>/dev/null; mf=`memfree`; ge "$mf" "$NEED_RAM_KB"; }

  report() {
    ID="`up`/$$/$D"
    echo "$ID" > "$D/report.id" 2>/dev/null
    log "$V"
    log "stick: $SL"
    log "report folder: $D"
    log "MemFree at start: `memfree` kB; stick free: `avail "$S"` kB"

    # ---- 1. the system as it is (light) ----
    ours
    dmesg                                            > "$D/dmesg.txt"       2>&1
    for f in /syslog.log /syslog.log.0 /syslog.log.1 /syslog.log.2 /syslog.log.3 /syslog.log.4 /syslog.log.5 /syslog.log.6 /syslog.log.7 /syslog.log.8; do
      [ -f "$f" ] && cp "$f" "$D/syslog${f#/syslog.log}.txt" 2>/dev/null
    done
    cat /proc/version                                > "$D/version.txt"     2>&1
    cat /proc/cmdline                                > "$D/cmdline.txt"     2>&1
    cat /proc/cpuinfo /proc/meminfo /proc/interrupts > "$D/sysinfo.txt"     2>&1
    cat /proc/mounts                                 > "$D/mounts.txt"      2>&1
    cat /proc/partitions /proc/devices               > "$D/partitions_devices.txt" 2>&1
    cat /proc/mtd                                    > "$D/mtd.txt"         2>&1
    for m in /sys/class/mtd/mtd*; do
      [ -d "$m" ] || continue
      for a in name type size erasesize writesize oobsize; do [ -f "$m/$a" ] && echo "${m##*/} $a `cat "$m/$a" 2>/dev/null`"; done
    done                                             > "$D/mtd_sysfs.txt"   2>&1
    cat /proc/modules                                > "$D/modules.txt"     2>&1
    ps                                               > "$D/ps.txt"          2>&1
    ls -la /dev /dev/snd                             > "$D/dev.txt"         2>&1
    cat /proc/bus/usb/devices                        > "$D/usb.txt"         2>&1
    ls -l /sys/bus/usb/devices                       >> "$D/usb.txt"        2>&1
    cat /proc/asound/cards /proc/asound/pcm          > "$D/asound.txt"      2>&1
    for s in /sys/class/sound/pcmC* /sys/class/sound/controlC*; do [ -f "$s/dev" ] && echo "$s `cat "$s/dev" 2>/dev/null`"; done > "$D/sound_nodes.txt" 2>&1
    ls /sys/class/net                                > "$D/net_ifaces.txt"  2>&1
    cat /proc/sys/vm/min_free_kbytes /proc/sys/vm/overcommit_memory > "$D/vm.txt" 2>&1
    # kernel settings, one "<path> <value>" line each ("<path> missing": no such file, e.g. sched_latency_ns without SCHED_DEBUG);
    # cat, not read: read takes a byte at a time, and a /proc/sys file read past its start ends (only its first byte)
    for f in /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor /sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies /proc/sys/vm/dirty_ratio /proc/sys/vm/dirty_background_ratio /proc/sys/vm/dirty_expire_centisecs /proc/sys/kernel/sched_latency_ns /proc/sys/kernel/sched_min_granularity_ns /proc/sys/kernel/sched_wakeup_granularity_ns /proc/sys/kernel/sched_compat_yield /proc/sys/kernel/sched_child_runs_first /proc/sys/kernel/sched_rt_runtime_us /proc/sys/kernel/sched_rt_period_us; do v=missing; [ -f $f ] && v=`cat $f`; echo $f $v; done > "$D/kparams.txt" 2>/dev/null
    { echo "== /proc/timer_list"; grep -e .resolution: -e event_handler: /proc/timer_list; } >> "$D/kparams.txt" 2>/dev/null
    log "1 system info written"

    # ---- 2. registers, read-only (regutil: ONE argument). Addresses: Rockbox imx233 register headers ----
    ours
    {
      echo "# HW_RTC_PERSISTENT1 bit0 FORCE_RECOVERY, bit1 NAND_SECONDARY_BOOT (IMX23RM 35); PERSISTENT3 & 0x1f = unit type"
      rr RTC_STAT        8005C010
      rr RTC_PERSISTENT0 8005C060
      rr RTC_PERSISTENT1 8005C070
      rr RTC_PERSISTENT2 8005C080
      rr RTC_PERSISTENT3 8005C090
      rr RTC_PERSISTENT4 8005C0A0
      rr RTC_PERSISTENT5 8005C0B0
      rr OCOTP_ROM0      8002C1A0
      rr OCOTP_ROM1      8002C1B0
      rr OCOTP_ROM2      8002C1C0
      rr OCOTP_VERSION   8002C220
      rr POWER_STS       800440C0
      rr DIGCTL_CHIPID   8001C310
      rr CLKCTRL_PLLCTRL0 80040000
      rr CLKCTRL_CPU 80040020
      rr CLKCTRL_HBUS 80040030
      rr CLKCTRL_EMI 800400A0
      rr CLKCTRL_FRAC 800400F0
      rr CLKCTRL_CLKSEQ 80040110
    } > "$D/regs.txt" 2>&1
    log "2 registers read (regs.txt)"

    # ---- 3. the boot structures (NCB/LDLB/DBBT, where both firmware copies are, bad blocks): kobs-ng dump ----
    # the NAND steps wait (up to ~60 s, once) for a kobs-ng that is not ours, i.e. the stock updater, and are all
    # skipped if it keeps running; each later NAND step is skipped if one has appeared since
    nand="yes"
    for _w in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do kobs_running || break; sleep 3; done
    kobs_running && nand=""
    ours
    if [ -n "$nand" ]; then
      nice -n 19 /usr/bin/kobs-ng dump -v            > "$D/kobs_dump.txt"   2>&1
      log "3 kobs-ng dump -v: rc $?"
    else
      log "3 NAND steps skipped: another kobs-ng (the stock updater?) kept running"
    fi

    # ---- 4. memory with the stock app settled ----
    sleep 15
    ours
    {
      echo "== uptime `up` s"; free; echo "== /proc/meminfo"; cat /proc/meminfo
      for p in `pidof cdmp_next`; do echo "== cdmp_next pid $p: /proc/$p/status"; cat "/proc/$p/status"; done
    } > "$D/mem.txt" 2>&1
    for p in `pidof cdmp_next`; do cat "/proc/$p/smaps" > "$D/smaps_cdmp_next_$p.txt" 2>&1; done
    log "4 memory written (mem.txt): MemFree `memfree` kB"
    sync

    # ---- 5. pre-flight of the player image (Addenda 40/41), as in v1 ----
    ours
    if [ -x /usr/bin/mdj_probe ]; then
      /usr/bin/mdj_probe                             > "$D/probe.txt"       2>&1
      echo "rc=$?"                                   >> "$D/probe.txt"
    fi
    if [ -f /usr/bin/mdj_dryrun_checker.sh ]; then
      ( sh -n /usr/bin/mdj_dryrun_checker.sh && echo "SYNTAX OK (the box's own /bin/sh parses it)" || echo "SYNTAX FAIL rc=$?" ) > "$D/checker_syntax.txt" 2>&1
      if [ -f /usr/bin/mdj_dryrun_wrapper.sh ]; then
        ( sh -n /usr/bin/mdj_dryrun_wrapper.sh && echo "WRAPPER SYNTAX OK (cdmp_next_checker.sh of the player image)" || echo "WRAPPER SYNTAX FAIL rc=$?" ) >> "$D/checker_syntax.txt" 2>&1
      fi
      MDJ_DRYRUN=1 MDJ_LOG=/dev/null sh /usr/bin/mdj_dryrun_checker.sh > "$D/checker_dryrun.txt" 2>&1
    fi
    log "5 probe + checker dry run written"
    sync

    # ---- 6, 7. the two firmware copies as the ROM reads them: kobs-ng extract (copy #1 first: it is the question) ----
    for c in 1 0; do
      if [ "$c" = "1" ]; then st=6; else st=7; fi
      ours
      av=`avail "$S"`
      if [ -z "$nand" ] || kobs_running; then
        log "$st extract #$c skipped: another kobs-ng (the stock updater?) is running"
      elif ! ge "$av" "$NEED_STICK_EXTRACT_KB"; then
        log "$st extract #$c skipped: stick free ${av:-?} kB < $NEED_STICK_EXTRACT_KB kB"
      elif ! ram_for_extract; then
        log "$st extract #$c skipped: MemFree ${mf:-?} kB (clean cache dropped) < $NEED_RAM_KB kB: its /tmp copy of the stream would not fit safely"
      else
        log "$st extract #$c: MemFree $mf kB (clean cache dropped), stick free $av kB"
        if [ "$c" = "1" ]; then
          nice -n 19 /usr/bin/kobs-ng extract -v -1 "$D/fw_copy1.sb" > "$D/fw_copy1.txt" 2>&1
        else
          nice -n 19 /usr/bin/kobs-ng extract -v -0 "$D/fw_copy0.sb" > "$D/fw_copy0.txt" 2>&1
        fi
        rc=$?
        ours
        echo "rc=$rc"                                >> "$D/fw_copy$c.txt"
        ls -l "$D/fw_copy$c.sb"                      >> "$D/fw_copy$c.txt" 2>&1
        ( cd "$D" && nice -n 19 md5sum "fw_copy$c.sb" ) >> "$D/md5.txt" 2>&1
        log "$st extract #$c (fw_copy$c.sb): rc $rc, MemFree after `memfree` kB"
        sync
      fi
    done

    # ---- 8. the whole boot partition, read as is (ECC-corrected data, no OOB; bad blocks in place): streamed ----
    ours
    sz=""; nm=""
    while read d s e n; do [ "$d" = "mtd0:" ] && { sz="$s"; nm="$n"; }; done < /proc/mtd
    case "$sz" in
      0[0-7][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F][0-9a-fA-F]) small=1 ;;   # < 128 MiB (8 hex digits)
      *) small="" ;;
    esac
    av=`avail "$S"`
    if [ -z "$small" ]; then
      log "8 boot partition dump skipped: mtd0 size '$sz' $nm (not under 128 MiB, or no /proc/mtd)"
    elif ! ge "$av" "$NEED_STICK_DUMP_KB"; then
      log "8 boot partition dump skipped: stick free ${av:-?} kB < $NEED_STICK_DUMP_KB kB"
    elif [ -z "$nand" ] || kobs_running; then
      log "8 boot partition dump skipped: another kobs-ng (the stock updater?) is running"
    else
      nice -n 19 cat /dev/mtd0 > "$D/mtd0_boot.bin" 2> "$D/mtd0_boot.txt"
      rc=$?
      ours
      { echo "mtd0 size 0x$sz $nm: cat rc $rc"; ls -l "$D/mtd0_boot.bin"; } >> "$D/mtd0_boot.txt" 2>&1
      ( cd "$D" && nice -n 19 md5sum mtd0_boot.bin ) >> "$D/md5.txt" 2>&1
      log "8 boot partition read (mtd0_boot.bin): rc $rc"
      sync
    fi

    # ---- 9. after: memory, kernel messages our reads caused (ECC on the raw-written NCB pages is expected), done ----
    ours
    {
      echo "== uptime `up` s"; free; cat /proc/meminfo
      for p in `pidof cdmp_next`; do echo "== cdmp_next pid $p"; cat "/proc/$p/status"; done
    } > "$D/mem_end.txt" 2>&1
    dmesg                                            > "$D/dmesg_end.txt"   2>&1
    log "9 finished"
    { echo "$V"; echo "finished at uptime `up` s"; cat "$D/report.txt"; } > "$D/DONE.txt" 2>&1
    sync
  }

  TRIED=""
  while true; do
    if find_stick; then
      D=""
      for n in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
        if mkdir "$S/MDJ_DEBUG/$n" 2>/dev/null; then D="$S/MDJ_DEBUG/$n"; break; fi
      done
      if [ -n "$D" ]; then
        report
        exit 0
      fi
      TRIED="$TRIED $S"            # full, read-only after all, or 30 reports already: leave it while it stays mounted
    fi
    sleep 3
  done
) < /dev/null > /dev/null 2>&1 &
fi
