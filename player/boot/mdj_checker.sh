#!/bin/sh
# mdj_checker.sh — the boot logic of the MDJ player image (FINDINGS Addendum 42). inittab starts
# /usr/bin/cdmp_next_checker.sh ONCE (`::once:/bin/sh /usr/bin/cdmp_next_checker.sh`) and nothing restarts it; in the
# player image that file is checker_wrapper.sh, which runs this script and, should it ever end (it never should: every
# path here ends in the player loop or in run_stock_forever, the stock keep-alive loop verbatim), stops any player left
# and runs the stock keep-alive loop itself. So even a shell error that kills this script ends in the stock app.
#
# The rule it exists for: the STOCK app — and with it the SHIFT+USB firmware updater, which lives inside cdmp_next —
# must stay reachable from the front panel or a USB stick, whatever our player does. Ways back to stock:
#   * MDJ_STOCK* (any case, any extension: MDJ_STOCK, mdj_stock.txt, a folder...) in the root of a FAT or NTFS stick
#       - at boot: checked here before any player starts (waits for a stick that is enumerating);
#       - at runtime: the player checks every partition of every stick it mounts and exits 42.
#   * SHIFT+EJECT held 3 s and let go, in the player (the driver's own GPIO fields: works with a wrong button map)
#     -> exit 42. The player writes $HO (MDJ_HANDOVER) FIRST, and that file counts as a hand-over whatever the exit
#     code turns out to be (a crash or a watchdog kill later in its shutdown).
#   * a player that cannot drive the hardware exits 43; one that crashes 3x within 30 s of starting, or 5x within
#     10 minutes, or stops answering its heartbeat for a minute (killed) is given up on.
#   Give-ups walk down the chain: a deployed override (mdj_net.py) -> MDJ/mdj_player from the stick -> the baked
#   /usr/bin/mdj_player -> the stock app.
#
# Boot parity with stock (Addendum 42): before anything else cdmp_next itself runs `udevtrigger` (every boot-time
# device gets its /dev node: ALSA, ptmx, rtc, input...) and then its driver-init table, in this order:
#   insmod /smscusbnet.ko; insmod /smsc9500.ko TurboMode=0 (the MDJ-900 LINK port); insmod /modexample.ko;
#   mknod /dev/keyb c 254 0; /dev/vfd 253; /dev/fbuf 252; /dev/wheel 250; (modprobe fuse; /nfs_init.sh; renices)
# We do the same, in the same order, so the device numbers and the hardware state are what the stock app produces;
# its own later insmod/mknod then fail harmlessly ("File exists"), as on every stock respawn. Not done: fuse and
# the NFS server (the stock LINK sharing; our player does not use them). cdmp_supervisor (long-EJECT: `killall
# cdmp_next; umount -l /tmp/0`, then retries a CD eject forever on units without a CD drive) is left as stock; the
# player remounts the stick if that umount hits it. The stick mount point /tmp/0 is the stock app's own; it finds a
# leftover mount busy and then reloads the whole USB stack, so nothing of ours stays mounted when stock starts.
#
# The stock BusyBox (1.15.0) has only 63 applets: ash cat chroot cp date dd df dmesg echo egrep env fdisk fgrep free
# getty grep halt ifconfig init insmod ip kill killall klogd ln ls lsmod md5sum mkdir mkfifo mknod modprobe mount mv
# nice pidof ping poweroff ps pwd reboot renice rm rmdir rmmod route rx sh sleep stty sync sysctl syslogd time top tty
# udhcpc umount uptime vi which zcip — no cut/chmod/head/tail/wc/od/expr, ash builtins for test/true/false, integer
# sleep only — and its ash has NO arithmetic expansion (a parse error that kills the whole script: Addendum 41). So:
# counters are strings ("", "x", "xx"), deadlines are background sleeps (polled with kill -0 when they last seconds;
# timer() and a file when they span a player's whole run), an ELF is recognised with dd, and `[ "$a" = "(" ]` is
# avoided (that ash's test takes the "(" for a parenthesis: x-prefix instead).
# checker_test.sh and boot_soak.py run this script under that exact BusyBox. MDJ_* environment overrides: tests only.

PLAYER=${MDJ_PLAYER_BIN:-/usr/bin/mdj_player}   # the baked player path (was MDJ_PLAYER; renamed per SAFETY B3, so
                                                # MDJ_PLAYER is free to be the opt-in stick MARKER, like MDJ_STOCK)
STOCK=${MDJ_STOCK_BIN:-/usr/bin/cdmp_next}
LOG=${MDJ_LOG:-/tmp/mdj_checker.log}
PLOG=${MDJ_PLOG:-/tmp/mdj_player.log}
PLOG_MAX=${MDJ_PLOG_MAX:-262144}
FLOG_MAX=1048576                                     # MDJ/last_fallback.log's cap (save_fallback_log)
OVERRIDE=${MDJ_OVERRIDE:-/tmp/mdj_player.override}
RAMPLAYER=${MDJ_RAMPLAYER:-/tmp/mdj_player}
NETD=${MDJ_NETD:-/usr/bin/mdj_netd}
NETTOKEN=${MDJ_NETTOKEN:-/tmp/mdj_net_token}         # the LAN daemon's shared secret, copied here from the MDJ_NET file
REPORT=${MDJ_REPORT:-/usr/bin/mdj_report}            # the read-only v2 report (baked in the add-on image); observe mode runs it
MNT=${MDJ_MNT:-/tmp/0}
PEEK=${MDJ_PEEK:-/tmp/mdj_peek}
NODEDIR=${MDJ_NODEDIR:-/tmp/mdj_dev}
SYSBLOCK=${MDJ_SYSBLOCK:-/sys/block}
SYSUSB=${MDJ_SYSUSB:-/sys/bus/usb/devices}
SYSSND=${MDJ_SYSSND:-/sys/class/sound}
PROCDEV=${MDJ_PROCDEVICES:-/proc/devices}
DEVDIR=${MDJ_DEVDIR:-/dev}
DRIVER=${MDJ_DRIVER:-/modexample.ko}
DRVDIR=${MDJ_DRVDIR:-}
UDEVTRIGGER=${MDJ_UDEVTRIGGER:-/sbin/udevtrigger}
HB=${MDJ_HB:-/tmp/mdj_hb}
HO=${MDJ_HANDOVER_FILE:-/tmp/mdj_handover}           # the player's hand-over note (MDJ_HANDOVER in its environment)
LATEF="$HB.late"; WINF="$HB.window"                  # timer() files: "past the early window", "the 10-minute window is over"
HOLD=${MDJ_HOLD:-/tmp/mdj_hold}                      # bring-up: while it exists, a stopped player is not restarted
HB_GRACE=${MDJ_HB_GRACE:-60}
HB_PERIOD=${MDJ_HB_PERIOD:-15}
EARLY=${MDJ_EARLY_SECS:-30}
WIN=${MDJ_WIN_SECS:-600}
STICK_WAIT_NONE=${MDJ_STICK_WAIT_NONE:-4}
STICK_WAIT_MAX=${MDJ_STICK_WAIT_MAX:-20}
STICK_SETTLE=${MDJ_STICK_SETTLE:-5}                  # a disk is there but nothing mounts (exFAT, no medium): stop after this
STICK_PLAYER_MAX=${MDJ_STICK_PLAYER_MAX:-4194304}    # MDJ/mdj_player is copied into RAM (ramfs): bigger is not a player
PINGOUT=${MDJ_PINGOUT:-/tmp/mdj_ping.out}
ELF_EM=${MDJ_ELF_EM:-(}                              # e_machine byte of a player: 0x28 "(" = ARM (tests run x86-64 mocks: ">")

start_netd=""; hatch=""; stick_player=""; stick_node=""; seen=""; stick_ro=""
efails=""; wfails=""; wtpid=""; RUN=""
# ---- v3 add-on image only (MDJ_FROM_RCLOCAL=1, set by firmware/addon/mdj_addon.sh in rc.local) ----
# Unset => this is the player image and the checker is the boot owner: behaviour is EXACTLY as before, every line
# below guarded by [ -n "$FROM_RCLOCAL" ]. Set => stock still owns the boot; the checker hands over ONLY if a
# MDJ_PLAYER marker is on the stick (opt-in), and otherwise steps aside so the stock app runs (observe mode).
FROM_RCLOCAL=${MDJ_FROM_RCLOCAL:-}
TAKEOVER_WAIT=${MDJ_TAKEOVER_WAIT:-20}               # seconds to spend stopping the stock keep-alive before our player
TERM_GRACE=${MDJ_TERM_GRACE:-8}                      # seconds cdmp_next gets to end on SIGTERM before SIGKILL (Addendum 58)
want_player=""; net_token=""; netd_started=""

say() { echo "[mdj_checker] $*" >> "$LOG" 2>/dev/null; echo "[mdj_checker] $*"; }
# stop a background job of ours and collect it: this ash keeps a job-table entry for every background job until it is
# waited for, and the boot runs for days (reviewer finding B6). SIGKILL: nothing of ours ignores it.
reap() { [ -n "$1" ] || return 0; kill -9 "$1" 2>/dev/null; wait "$1" 2>/dev/null; return 0; }
# a deadline that outlives the moment it passes: after $1 s the file $2 appears, and the job then idles (exec, so no
# child is left behind) until it is reaped. Its PID therefore stays OURS until reap() kills it: a timer that had exited
# would have been collected by ash during some later wait, and hours into a set its PID could belong to anything.
# Deadline passed <=> the file exists. ($! after the call is the job.)
timer() { rm -f "$2"; ( sleep "$1"; echo x > "$2" 2>/dev/null; exec sleep 2147483647 ) & }

# ---------- small helpers (stock applets + ash builtins only) ----------
is_loaded() { lsmod | grep -q "^$1 "; }
# an ARM ELF? (dd, not od/hexdump; the e_machine byte 0x28 is "(", compared with an x-prefix)
arm_elf() {
    [ -f "$1" ] || return 1
    m=`dd if="$1" bs=1 skip=1 count=3 2>/dev/null`; e=`dd if="$1" bs=1 skip=18 count=1 2>/dev/null`
    [ "x$m" = "xELF" ] && [ "x$e" = "x$ELF_EM" ]
}
# a player that runs on this box and is ours: an ARM ELF answering --ping within 5 s (nothing touched by --ping)
valid_player() {
    arm_elf "$1" || return 1
    rm -f "$PINGOUT"; "$1" --ping > "$PINGOUT" 2>/dev/null < /dev/null & pp=$!
    sleep 5 & pt=$!
    while kill -0 $pp 2>/dev/null && kill -0 $pt 2>/dev/null; do sleep 1; done
    if kill -0 $pp 2>/dev/null; then reap $pp; reap $pt; return 1; fi
    reap $pp; reap $pt
    ans=""; read ans < "$PINGOUT" 2>/dev/null; rm -f "$PINGOUT"
    [ "$ans" = "mdj_player ping ok" ]
}
# a file's size in bytes from `ls -l` (no stat/wc applets on the box); empty if it cannot be read
file_size() { set -- `ls -l "$1" 2>/dev/null`; echo "$5"; }
# a disk sysfs knows: the stick has enumerated (its partitions appear with it)
any_disk() { for d in "$SYSBLOCK"/sd*; do [ -d "$d" ] && return 0; done; return 1; }
# any USB interface of class 08 (mass storage) on the bus: a stick is there, even before it has a block device
usb_storage_attached() {
    for f in "$SYSUSB"/*/bInterfaceClass; do
        [ -f "$f" ] || continue
        c=""; read c < "$f" 2>/dev/null
        [ "$c" = "08" ] && return 0
    done
    return 1
}

# ---------- boot parity with the stock app ----------
load_ko() {   # $1 file, $2 module name, rest: parameters — cdmp_next's driver-init table, one entry
    f=$1; m=$2; shift 2
    if [ ! -f "$f" ]; then say "$f missing"; return 1; fi
    if is_loaded "$m"; then say "$m already loaded"; return 0; fi
    if insmod "$f" "$@"; then say "loaded $f $*"; else say "insmod $f $* FAILED (rc $?)"; fi
}
alsa_nodes() {   # fallback: udevtrigger normally made them; sysfs has the numbers ("116:48"). Idempotent.
    [ -d "$SYSSND" ] || return 0
    [ -d "$DEVDIR/snd" ] || mkdir "$DEVDIR/snd"
    for s in "$SYSSND"/pcmC* "$SYSSND"/controlC*; do
        n=${s##*/}
        if [ -f "$s/dev" ] && [ ! -e "$DEVDIR/snd/$n" ]; then
            read mm < "$s/dev"
            mknod "$DEVDIR/snd/$n" c "${mm%:*}" "${mm#*:}" && say "made $DEVDIR/snd/$n ($mm)"
        fi
    done
}
stock_parity_init() {
    if [ -x "$UDEVTRIGGER" ]; then "$UDEVTRIGGER" && say "boot-time device events replayed ($UDEVTRIGGER), as cdmp_next does first"
    else say "$UDEVTRIGGER missing: boot-time device nodes may be missing"; fi
    load_ko "${DRVDIR:-}/smscusbnet.ko" smscusbnet
    load_ko "${DRVDIR:-}/smsc9500.ko" smsc9500 TurboMode=0
    load_ko "$DRIVER" modexample        # its init puts the USB mux on the front socket: the stick appears after this
    [ -e "$DEVDIR/keyb" ]  || mknod "$DEVDIR/keyb"  c 254 0
    [ -e "$DEVDIR/vfd" ]   || mknod "$DEVDIR/vfd"   c 253 0
    [ -e "$DEVDIR/fbuf" ]  || mknod "$DEVDIR/fbuf"  c 252 0
    [ -e "$DEVDIR/wheel" ] || mknod "$DEVDIR/wheel" c 250 0
    alsa_nodes
}
# the control driver registers five char devices called cdmp_drv with dynamic majors 254..250, and both apps hard-code
# those numbers. With the stock load order they always match; if 254 were anyone else's, our player would send LED
# records and ioctls to a foreign device — so it must be the control driver's before our player may run.
driver_majors_ok() { grep -q "^254 cdmp_drv\$" "$PROCDEV" 2>/dev/null; }

# ---------- the stick at boot: wait for it, mount it read-only, read what it says, unmount ----------
try_mount() {   # $1 node; the stock app's own vfat options first (cdmp_next: try_mount vfat "shortname=winnt,utf8=1"), then NTFS
    mount -t vfat -o ro,shortname=winnt,utf8=1 "$1" "$PEEK" 2>/dev/null && return 0
    mount -t vfat -o ro "$1" "$PEEK" 2>/dev/null && return 0
    mount -t ntfs -o ro,nls=utf8 "$1" "$PEEK" 2>/dev/null && return 0
    return 1
}
unpeek() {   # and make sure: a leftover read-only mount makes the stock app's rw mount fail and reload the USB stack
    umount "$PEEK" 2>/dev/null
    if grep -q " $PEEK " /proc/mounts 2>/dev/null; then umount -l "$PEEK" 2>/dev/null; say "peek mount needed a lazy unmount"; fi
}
# MDJ_READONLY* in the peeked root, as the player matches it (any case or extension, file or folder): no stick write
ro_mark() { for f in "$PEEK"/[Mm][Dd][Jj]_[Rr][Ee][Aa][Dd][Oo][Nn][Ll][Yy]*; do [ -e "$f" ] && stick_ro=1; done; }
examine() {   # $1 = a block device's sysfs dir. Our own node from its dev numbers: no wait for udevd, whose queue is
              # still full of the boot-time events replayed a moment ago
    [ -f "$1/dev" ] || return 1
    mm=""; read mm < "$1/dev" 2>/dev/null; [ -n "$mm" ] || return 1
    n=${1##*/}; node="$NODEDIR/$n"
    mkdir -p "$NODEDIR" "$PEEK"
    [ -b "$node" ] || mknod "$node" b "${mm%:*}" "${mm#*:}" 2>/dev/null || return 1
    try_mount "$node" || return 1
    stick_node="$node"; seen="$seen $n"; ro_mark
    for f in "$PEEK"/[Mm][Dd][Jj]_[Ss][Tt][Oo][Cc][Kk]*; do [ -e "$f" ] && hatch="$n: ${f##*/}"; done
    for f in "$PEEK"/[Mm][Dd][Jj]_[Nn][Ee][Tt]*; do
        [ -e "$f" ] && start_netd=1
        # a token (the LAN daemon's shared secret) is the first line of the MDJ_NET file, if it is a regular file
        [ -z "$net_token" ] && [ -f "$f" ] && read net_token < "$f" 2>/dev/null
    done
    # the opt-in player MARKER: MDJ_PLAYER in any case, file OR folder, matched EXACTLY (SAFETY B3: not
    # mdj_player.armv5, MDJ_PLAYER_OLD or MDJ_PLAYER.txt — so no trailing glob). Only consulted in add-on mode.
    for f in "$PEEK"/[Mm][Dd][Jj]_[Pp][Ll][Aa][Yy][Ee][Rr]; do [ -e "$f" ] && want_player="$n: ${f##*/}"; done
    if [ -z "$stick_player" ] && [ -f "$PEEK/MDJ/mdj_player" ]; then
        sz=`file_size "$PEEK/MDJ/mdj_player"`
        if [ -n "$sz" ] && [ "$sz" -le "$STICK_PLAYER_MAX" ] 2>/dev/null; then
            rm -f "$RAMPLAYER"
            if cp "$PEEK/MDJ/mdj_player" "$RAMPLAYER" 2>/dev/null; then stick_player=copied; else rm -f "$RAMPLAYER"; say "could not copy MDJ/mdj_player into RAM"; fi
        else say "MDJ/mdj_player on $n: size ${sz:-unknown}, the limit is $STICK_PLAYER_MAX bytes: not copied into RAM, ignored"; fi
    fi
    unpeek
    return 0
}
peek_once() {   # every sd* disk sysfs knows; its partitions, else the whole disk (a "superfloppy" stick)
    any=""
    for d in "$SYSBLOCK"/sd*; do
        [ -d "$d" ] || continue
        got=""
        for p in "$d"/"${d##*/}"[0-9]*; do [ -d "$p" ] && examine "$p" && got=1; done
        [ -n "$got" ] || { examine "$d" && got=1; }
        [ -n "$got" ] && any=1
    done
    [ -n "$any" ]
}
peek_stick() {
    # phase 1: up to STICK_WAIT_NONE s for anything; without a USB storage device on the bus there is nothing to wait for
    sleep "$STICK_WAIT_NONE" & t=$!
    while :; do
        if peek_once; then reap $t; return 0; fi
        if usb_storage_attached; then reap $t; break; fi
        if ! kill -0 $t 2>/dev/null; then reap $t; say "no USB storage device within $STICK_WAIT_NONE s: not waiting for a stick"; return 1; fi
        sleep 1
    done
    # phase 2: a stick is enumerating (usb-storage waits delay_use = 1 s on this kernel, then the SCSI scan): up to
    # STICK_WAIT_MAX s — but once its disk is in sysfs (the partitions come with it) and still nothing mounts (exFAT, a
    # card reader without a card), only STICK_SETTLE s more: every boot with such a stick waited the whole 20 s (C1)
    say "a USB storage device is attached: waiting up to $STICK_WAIT_MAX s for a FAT/NTFS volume"
    sleep "$STICK_WAIT_MAX" & t=$!; st=""
    while kill -0 $t 2>/dev/null; do
        if peek_once; then reap $t; reap $st; return 0; fi
        if [ -z "$st" ] && any_disk; then sleep "$STICK_SETTLE" & st=$!; fi
        if [ -n "$st" ] && ! kill -0 $st 2>/dev/null; then
            reap $t; reap $st; say "the stick's disk is there but no FAT/NTFS volume on it mounts (exFAT? no medium?): not waiting longer"; return 1
        fi
        sleep 1
    done
    reap $t; reap $st
    say "the USB storage device gave no mountable FAT/NTFS volume within $STICK_WAIT_MAX s"
    return 1
}

# ---------- the stock app ----------
# a failure that sends the unit to stock is worth a note on the stick for the next boot's owner — only on a stick set up
# for this player (an MDJ folder) without MDJ_READONLY*, mounted with the stock app's options, unmounted before stock
# starts. Appended, never rewritten: a rewrite frees the old chain, and a pull before the unmount's writes end can leave
# the entry on clusters the FAT marks free (S1; seventh review boot-1). Nothing once it holds FLOG_MAX (the player's own
# log cap): it outgrows that by one record (the two logs) at most.
save_fallback_log() {
    [ -n "$stick_node" ] && [ -b "$stick_node" ] || return 0
    mkdir -p "$PEEK"
    # FIRST detach the read-only mount a crashed player leaves on $MNT: one superblock per device, and the kernel refuses
    # the rw mount below beside it (EBUSY; 2.6.31 get_sb_bdev, as unpeek() knows: sixth review boot-1). Never on the update
    # path: the callers (give_up, the driver-majors and the no-player-binary hand-backs) run after takeover_from_stock
    # returned, and no_takeover_update -- the one place a stock update stops us -- never returns.
    umount -l "$MNT" 2>/dev/null
    # look first, read-only, once, as the rw mount would: MDJ_READONLY* (at the boot's peek, or now: a stick swapped in since
    # has the same node), the MDJ folder, the log's size. The rw mount only for an append; none if the look fails
    sz=""
    if [ -z "$stick_ro" ] && mount -t vfat -o ro,shortname=winnt,utf8=1 "$stick_node" "$PEEK" 2>/dev/null; then
        ro_mark; fl="$PEEK/MDJ/last_fallback.log"
        if [ -f "$fl" ]; then sz=`file_size "$fl"`; elif [ -e "$fl" ]; then sz='?'; elif [ -d "$PEEK/MDJ" ]; then sz=0; fi
        unpeek
    fi
    if [ -n "$stick_ro" ]; then say "MDJ_READONLY on the stick: no MDJ/last_fallback.log"; return 0; fi
    [ -n "$sz" ] || return 0
    if ! [ "$sz" -lt "$FLOG_MAX" ] 2>/dev/null; then say "MDJ/last_fallback.log holds $sz bytes, the cap is $FLOG_MAX: nothing appended"; return 0; fi
    mount -t vfat -o rw,shortname=winnt,utf8=1 "$stick_node" "$PEEK" 2>/dev/null || return 0
    # a subshell, not { }: a redirection error on a compound command may end a POSIX shell (a full stick)
    ( echo "mdj_checker gave the unit to the stock app: $1"; echo "---- checker log ----"; cat "$LOG"; echo "---- player log ----" && { [ ! -e "$PLOG" ] || cat "$PLOG"; } ) 2>/dev/null >> "$fl" &&
        say "appended to MDJ/last_fallback.log on the stick" || say "could not append to MDJ/last_fallback.log (stick full, read-only or gone)"
    # the unmount writes the log out. No global sync: it would also commit the stock app's settings UBIFS, still mounted
    # after a takeover (brick_audit.py R8 pins the boot scripts at zero). run_stock_forever detaches $MNT again.
    unpeek
}
run_stock_forever() {
    say "running STOCK cdmp_next ($1)"
    reap "$wtpid"; wtpid=""
    # nothing of ours may stay mounted: the stock app mounts the stick itself on /tmp/0
    umount -l "$MNT" 2>/dev/null; unpeek
    stock_keepalive
}
# the stock checker's loop, verbatim (cwd /, as inittab gives it: program_was_reboot lands where cdmp_next reads it).
# Never returns. Also run on its own when a stock update stops the takeover (no_takeover_update): no unmount there.
stock_keepalive() {
    first_start=1
    while true; do
        if [ "`pidof -s cdmp_next`" ]; then sleep 1
        else
            if [ "$first_start" = "1" ]; then first_start=0; else echo "1" > program_was_reboot; fi
            $STOCK &
            [ -n "$MDJ_TEST_ONESHOT" ] && exit 0
        fi
    done
}

# ---------- v3 add-on: start the LAN debug daemon, and take the box over from the stock keep-alive ----------
# start mdj_netd once, with a token if the MDJ_NET file carried one (an unauthenticated root shell otherwise)
start_netd_now() {
    [ -n "$netd_started" ] && return 0
    if [ ! -x "$NETD" ]; then say "MDJ_NET on the stick but $NETD is missing"; return 0; fi
    tokarg=""
    if [ -n "$net_token" ]; then
        if echo "$net_token" > "$NETTOKEN" 2>/dev/null; then tokarg="--token-file $NETTOKEN"; fi
    fi
    "$NETD" --log "$LOG" --plog "$PLOG" --override "$OVERRIDE" $tokarg > /dev/null 2>&1 &
    netd_started=1
    # keyed on what was actually passed, not on the token variable (review, Addendum 50): without --token-file the
    # daemon fails closed -- the shell and the files service refuse, only the beacon and the log stream serve
    if [ -n "$tokarg" ]; then say "MDJ_NET: LAN debug daemon started ($NETD, shell :7000 etc., a token is required)"
    else say "MDJ_NET: LAN debug daemon started ($NETD) with NO TOKEN: shell and files DISABLED, beacon and log only -- put a token on the first line of the MDJ_NET file"; fi
}
# Add-on image only: stock's inittab runs `::once:/bin/sh /usr/bin/cdmp_next_checker.sh` (the keep-alive that spawns
# cdmp_next) a moment AFTER rcS, i.e. around when we get here. To run our player instead we must stop that loop and
# cdmp_next. The loop is a `/bin/sh /usr/bin/cdmp_next_checker.sh` whose comm is "sh" (so pidof/killall can't single it
# out), so we find it by cmdline: `grep -l cdmp_next_checker /proc/PID/cmdline` matches ONLY it — not our own
# `mdj_checker.sh`, not `cdmp_next` (a shorter string). We never signal pid 1. Bounded: once the loop is gone it is an
# inittab `once` action and is never respawned, so cdmp_next it would restart stays dead too.
# A stock update sets NAND_SECONDARY_BOOT (FB00 1), runs kobs-ng through a shell, waits 1.5 s, then clears the bit
# (FB00 0; cdmp_next 0x7d03c-0x7d058): a kill of cdmp_next in between leaves it set, and the next boot comes from the
# other firmware copy (INIT-12, Addendum 57). So before EVERY kill of the takeover, update_window: no kill while kobs-ng
# runs, nor while the last "!!! recovery mode" line in the kernel log is the asserted one (the control driver printk()s
# "... asserted" at each FB00(1), "... deasserted" at each FB00(0): HARDWARE-ABI 0x4004FB00). The log covers the whole window,
# kobs-ng or not: a file name the box's sh refuses ("(1)": kobs-ng never starts), one kobs-ng cannot open (a space: it
# exits at once), the 1.5 s after kobs-ng ends. The takeover stops there and the stock app keeps the unit -- with this
# script as its keep-alive if the stock one is already stopped (stock_keepalive never returns), else by stepping aside
# as observe mode does. One read, its last such line: counting the two kinds failed when an earlier update's asserted line
# had left the ring and its deasserted one had not (second review S18). Still open: a kill decided in the instant before
# FB00(1)'s printk (the driver stores the bit first, then printk()s, and the kernel is preemptible: the check finds no
# window, the updater's ioctl comes, then our kill), the current FB00(1) line pushed out of the ring by later kernel output
# (the box's dmesg reads the whole ring), and a dmesg that fails (then pidof alone guards). BRINGUP §0 still forbids an
# update with an MDJ_PLAYER stick in, and any computer on the rear USB-B then (the stock app's second updater, in MIDI/HID mode).
updating() { [ -n "`pidof kobs-ng`" ]; }            # the one line that may name kobs-ng (brick_audit.py R3 pins it)
fb00_window() {   # open while the LAST "!!! recovery mode" line of the kernel log is the asserted one (one read: no race between two)
    l=`dmesg 2>/dev/null | grep "!!! recovery mode " | { x=""; while read y; do x=$y; done; echo "$x"; }`
    case "$l" in *"!!! recovery mode asserted"*) return 0;; esac
    return 1
}
update_window() { updating || fb00_window; }
no_takeover_update() {
    reap "$ttpid"; rm -f "$HB.takeover"; reap "$tgpid"; tgpid=""; rm -f "$HB.term"
    if [ -n "$stick_player" ]; then rm -f "$RAMPLAYER"; stick_player=""; fi     # no player this boot: its RAM copy goes
    if [ -n "$killed_ka" ]; then
        # the stock keep-alive is gone, so this script takes its place: the loop alone. Not run_stock_forever: its
        # umount -l "$MNT" would detach the stick the update reads from (/tmp/0 is the stock app's own mount now)
        say "running STOCK cdmp_next (a stock update is running: no takeover, the stock keep-alive was stopped)"
        stock_keepalive
    fi
    say "add-on: a stock update is running: no takeover, the stock app keeps the unit"
    exit 0
}
takeover_from_stock() {
    say "add-on: MDJ_PLAYER opted in ($1) -> stopping the stock keep-alive, then running our player"
    timer "$TAKEOVER_WAIT" "$HB.takeover"; ttpid=$!   # the deadline: the file appears after TAKEOVER_WAIT s (no arithmetic)
    gone=""; seen_ka=""; killed_ka=""; tgpid=""
    while [ ! -e "$HB.takeover" ]; do
        kicked=""; ms=""; ka=""
        for pf in /proc/[0-9]*/cmdline; do
            [ -f "$pf" ] || continue
            grep -l cdmp_next_checker "$pf" > /dev/null 2>&1 || continue
            p=${pf#/proc/}; p=${p%/cmdline}; kst=""; read -r kst 2>/dev/null < "/proc/$p/stat"
            kst=${kst##*) }; kst=${kst#* }; ms="$ms $p"; [ "${kst%% *}" = 1 ] && ka="$ka $p"   # its parent: the field after the state
        done
        # the keep-alive is init's child (inittab ::once). While it lives, its forks are left alone: they carry its cmdline until
        # they exec, and a killed backquote child makes the stock loop start a second cdmp_next at once (the third review; the
        # second review's S22: a fork's kill made this script start a loop of its own). Once it is gone they are init's orphans,
        # taken in the next pass. No match of init's: every match, as before, and none of them is the keep-alive.
        if [ -n "$ka" ]; then iska=1; else iska=""; ka=$ms; fi
        for p in $ka; do [ "$p" = 1 ] && continue
            update_window && no_takeover_update
            kill "$p" 2>/dev/null; kicked=1; seen_ka=1; [ -n "$iska" ] && killed_ka=1
        done
        if [ -n "`pidof -s cdmp_next`" ]; then
            update_window && no_takeover_update
            # its SIGTERM handler calls printf/syslog/system from signal context in a threaded app and can hang (INIT-9:
            # the unit stayed dark until a power-cycle): TERM_GRACE s after the first SIGTERM, SIGKILL
            if [ -z "$tgpid" ]; then timer "$TERM_GRACE" "$HB.term"; tgpid=$!; fi
            if [ -e "$HB.term" ]; then say "add-on: cdmp_next still running $TERM_GRACE s after SIGTERM: SIGKILL"; killall -9 cdmp_next 2>/dev/null
            else killall cdmp_next 2>/dev/null; fi
            kicked=1
        fi
        # "nothing to kill" means "stopped" only once the keep-alive has been SEEN: it is an inittab once-action that
        # starts a moment after rc.local, and before it exists a clean pass means "not started yet" (review, Addendum 50)
        if [ -z "$kicked" ] && [ -n "$seen_ka" ]; then
            if [ -n "$gone" ]; then reap "$ttpid"; rm -f "$HB.takeover"; reap "$tgpid"; tgpid=""; rm -f "$HB.term"; say "add-on: the stock keep-alive and cdmp_next are stopped"; return 0; fi
            gone=1                                   # one clean pass; confirm with a second before we trust it
        else gone=""; fi
        sleep 1
    done
    reap "$ttpid"; rm -f "$HB.takeover"; reap "$tgpid"; tgpid=""; rm -f "$HB.term"
    if [ -z "$seen_ka" ]; then say "add-on: WARNING the stock keep-alive never appeared within $TAKEOVER_WAIT s, starting our player anyway (should it start later, /dev/keyb is single-open so only one app drives it -- pull the stick and power-cycle to get a stock unit back)"
    else say "add-on: WARNING still saw the stock keep-alive or cdmp_next after $TAKEOVER_WAIT s, starting our player anyway (/dev/keyb is single-open so only one app drives it -- pull the stick and power-cycle to get a stock unit back)"; fi
}

# ---------- the player ----------
pick_player() {   # the most-preferred candidate still in the running; RUN="" if none
    RUN=""
    if [ -e "$OVERRIDE" ]; then
        if valid_player "$OVERRIDE"; then RUN="$OVERRIDE"; return 0; fi
        say "the deployed override $OVERRIDE is not a working ARM player: removed"; rm -f "$OVERRIDE"
    fi
    if [ -n "$stick_player" ]; then RUN="$RAMPLAYER"; return 0; fi
    [ -x "$PLAYER" ] && RUN="$PLAYER"
}
give_up() {   # $1 reason: drop the current candidate; past the baked player, the stock app
    say "$1: giving up on $RUN"
    efails=""; wfails=""; reap "$wtpid"; wtpid=""
    if [ "$RUN" = "$OVERRIDE" ]; then rm -f "$OVERRIDE"; return 0; fi
    if [ "$RUN" = "$RAMPLAYER" ] && [ "$RAMPLAYER" != "$PLAYER" ]; then rm -f "$RAMPLAYER"; stick_player=""; return 0; fi
    save_fallback_log "$1"
    run_stock_forever "$1"
}
watchdog() {   # $1 = the player's pid (a background subshell). Never touches a player that never made a heartbeat.
    sleep "$HB_GRACE"
    armed=""; miss=""
    while kill -0 "$1" 2>/dev/null; do
        if [ -e "$HB" ]; then armed=1; miss=""; rm -f "$HB"
        elif [ -n "$armed" ]; then
            miss="${miss}x"
            if [ "$miss" = "xxxx" ]; then say "player $1 stopped answering (no heartbeat for 4 x $HB_PERIOD s): killed"; kill -9 "$1" 2>/dev/null; return 0; fi
        fi
        sleep "$HB_PERIOD"
    done
}
rotate_plog() {   # between runs: the player log lives in RAM
    [ -f "$PLOG" ] || return 0
    set -- `ls -l "$PLOG" 2>/dev/null`
    if [ -n "$5" ] && [ "$5" -gt "$PLOG_MAX" ] 2>/dev/null; then mv -f "$PLOG" "$PLOG.1" && say "player log rotated ($5 bytes)"; fi
}

# ---------- MDJ_DRYRUN: report the decision, change nothing (the instrument image runs this: Addendum 40) ----------
if [ -n "$MDJ_DRYRUN" ]; then
    read _lx _ver _krel _rest < /proc/version 2>/dev/null   # no uname applet on the box
    say "DRY RUN on kernel ${_krel:-?} — reporting the decision, changing nothing"
    [ -x "$UDEVTRIGGER" ] && say "  boot parity: would replay boot-time device events ($UDEVTRIGGER)" || say "  boot parity: $UDEVTRIGGER absent"
    for k in "${DRVDIR:-}/smscusbnet.ko" "${DRVDIR:-}/smsc9500.ko" "$DRIVER"; do
        [ -f "$k" ] && say "  driver: would insmod $k" || say "  driver: $k absent"
    done
    is_loaded modexample && say "  driver: already loaded"
    driver_majors_ok && say "  driver: 254 is cdmp_drv (the control driver's device numbers are stock's)" || say "  driver: 254 is not (yet) cdmp_drv in $PROCDEV"
    if [ -d "$SYSSND" ]; then for s in "$SYSSND"/pcmC* "$SYSSND"/controlC*; do [ -f "$s/dev" ] && say "  alsa: would ensure /dev/snd/${s##*/} (`cat "$s/dev"`)"; done; fi
    for d in "$SYSBLOCK"/sd*; do [ -d "$d" ] && say "  stick: ${d##*/} in sysfs"; done
    usb_storage_attached && say "  stick: a USB storage interface is on the bus"
    if arm_elf "$PLAYER"; then say "  player (baked): $PLAYER present, ARM ELF"; else say "  player (baked): $PLAYER MISSING or not an ARM ELF"; fi
    [ -e "$OVERRIDE" ] && say "  player: would try the deployed override $OVERRIDE first"
    say "  stock fallback: $STOCK `[ -x "$STOCK" ] && echo present+exec || echo MISSING`"
    say "  netd: `[ -x "$NETD" ] && echo present || echo absent` (started only if MDJ_NET on the stick)"
    miss=""; for a in cat cp dd dmesg grep insmod kill killall ls lsmod mkdir mknod mount mv pidof renice rm sleep umount; do which $a > /dev/null 2>&1 || miss="$miss $a"; done
    if [ -z "$miss" ]; then say "  applets: every command this script and checker_wrapper.sh run is on PATH"; else say "  applets: MISSING on PATH:$miss"; fi
    say "DRY RUN end (rc 0)"
    exit 0
fi

# ---------- boot ----------
stock_parity_init
umount -l "$MNT" 2>/dev/null; unpeek                 # nothing left from an earlier start
if peek_stick; then say "stick looked at:$seen"; fi
# v3 add-on image: stock owns the boot unless MDJ_PLAYER opted in. stock_parity_init above only replayed stock's own
# idempotent device setup (so the front stick enumerated for the peek); the stock app re-does it harmlessly.
if [ -n "$FROM_RCLOCAL" ]; then
    if [ -z "$want_player" ] || [ -n "$hatch" ]; then
        # OBSERVE MODE: do not take over. Start the opt-in debug daemon and the read-only report, then step aside so
        # the stock keep-alive (inittab's cdmp_next_checker.sh, a moment from now) starts the stock app.
        [ -n "$start_netd" ] && start_netd_now
        if [ -x "$REPORT" ]; then "$REPORT" start; say "add-on: read-only report started ($REPORT)"; fi
        say "add-on: stock keeps the boot${hatch:+ (MDJ_STOCK on the stick: $hatch)}${want_player:+ -- MDJ_PLAYER ignored because MDJ_STOCK is present}"
        exit 0
    fi
    takeover_from_stock "$want_player"               # MDJ_PLAYER, no MDJ_STOCK: fall through to the player lifecycle
fi
[ -n "$hatch" ] && run_stock_forever "MDJ_STOCK on the stick ($hatch)"
if ! driver_majors_ok; then
    save_fallback_log "control driver not at 254 in $PROCDEV"
    run_stock_forever "control driver not at the stock device numbers (no '254 cdmp_drv' in $PROCDEV): not risking our player"
fi
if [ -n "$stick_player" ]; then
    if valid_player "$RAMPLAYER"; then say "using MDJ/mdj_player from the stick"
    else say "MDJ/mdj_player on the stick is not a working ARM player: ignored"; rm -f "$RAMPLAYER"; stick_player=""; fi
fi
renice +20 -p `pidof udevd` > /dev/null 2>&1        # cdmp_next's table does this too: udev out of the audio path's way

[ -n "$start_netd" ] && start_netd_now             # idempotent: in add-on takeover mode it may already be up

# ---------- run the player ----------
while true; do
    pick_player
    [ -n "$RUN" ] || { save_fallback_log "no player binary"; run_stock_forever "no player binary"; }
    rotate_plog
    # NOT `: >> "$PLOG"`: ':' is a POSIX *special* built-in, and a redirection error on one makes a non-interactive
    # shell EXIT — a full or read-only /tmp would kill this script, which nothing restarts (Addendum 42). cat is an
    # external applet: the redirection happens (and fails) in the child.
    cat /dev/null 2>/dev/null >> "$PLOG" || PLOG=/dev/null      # (2>/dev/null first: ash applies redirections left to right)
    umount -l "$MNT" 2>/dev/null                     # a crashed run's mount: the player mounts afresh
    rm -f "$HB"                                      # a stale heartbeat must not arm the watchdog for a player that never makes one
    rm -f "$HO"                                      # only THIS run's hand-over note counts
    say "starting $RUN"
    MDJ_HEARTBEAT="$HB" MDJ_HANDOVER="$HO" "$RUN" < /dev/null >> "$PLOG" 2>&1 &
    ppid=$!
    ( watchdog $ppid; exec sleep 2147483647 ) & wdpid=$!      # idles once done, like timer(): reaped below, never earlier
    timer "$EARLY" "$LATEF"; tpid=$!
    wait $ppid; rc=$?
    if [ -e "$LATEF" ]; then early=0; else early=1; fi
    reap $tpid; reap $wdpid
    if [ -e "$HO" ]; then why=""; read why < "$HO" 2>/dev/null
        run_stock_forever "the player handed over: ${why:-no reason given} (rc $rc)"; fi
    # bring-up from the serial console or mdj_net.py: every cdmp_drv device is single-open, so mdj_input_test and
    # mdj_output_test can only open /dev/keyb while no player holds it — `touch /tmp/mdj_hold; killall mdj_player`, use
    # the tools, `rm /tmp/mdj_hold`, and the player comes back. Not counted as a failure. RAM only: gone at the next boot.
    if [ -e "$HOLD" ]; then
        say "player exited rc=$rc while $HOLD exists: not restarting it until that file is removed"
        while [ -e "$HOLD" ]; do sleep 1; done
        say "$HOLD removed: starting the player again"; continue
    fi
    case "$rc" in
        42) run_stock_forever "the player handed over (rc 42)";;
        43) say "player exited rc=43: it cannot drive this hardware"; give_up "cannot drive this hardware (rc 43)"; continue;;
    esac
    if [ "$early" = 1 ]; then efails="${efails}x"; else efails=""; fi
    if [ "$rc" != 0 ]; then
        if [ -z "$wtpid" ] || [ -e "$WINF" ]; then reap "$wtpid"; wfails=""; timer "$WIN" "$WINF"; wtpid=$!; fi
        wfails="${wfails}x"
    fi
    if [ "$early" = 1 ]; then say "player exited rc=$rc within $EARLY s (early exits in a row: ${#efails}; abnormal exits in this window: ${#wfails})"
    else say "player exited rc=$rc after more than $EARLY s (abnormal exits in this window: ${#wfails})"; fi
    if [ "$efails" = "xxx" ]; then give_up "crashed 3x within $EARLY s of starting"; continue; fi
    if [ "$wfails" = "xxxxx" ]; then give_up "5 abnormal exits within $WIN s"; continue; fi
    sleep 1
done
