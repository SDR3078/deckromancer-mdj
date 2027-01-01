#!/usr/bin/env bash
# checker_test.sh — the boot emulator for mdj_checker.sh (FINDINGS Addendum 42).
# Runs the checker the way the box does: ONLY the stock BusyBox 1.15.0 applets on PATH, under the box's REAL ash when
# CK_BUSYBOX_ROOT points at the extracted stock rootfs (dash + host applets otherwise). Around it:
#   * a USB stick on a timeline: its USB interface (class 08) and its block device appear in a fake sysfs some time
#     after the control driver's insmod (that is what switches the USB mux to the front socket on the unit);
#     volumes are FAT, NTFS or exFAT (unmountable), partitioned or "superfloppy"; hatch names as people write them;
#   * stubs: insmod/lsmod (with the load order traced), mount/umount (volumes copied in/out; rw mounts written back),
#     udevtrigger, the stock app, mdj_netd; a fake /proc/devices; dmesg (the kernel log a scenario writes: the control
#     driver's FB00 lines);
#   * boot_mock.c as every player candidate (baked, stick override, deployed override): scripted exits, crashes,
#     hangs, heartbeats, --ping answers. Host binaries, so the checker's ELF check runs with MDJ_ELF_EM=">".
# Every scenario asserts where the boot ENDS (a player running, or the stock app started) and what happened on the way.
# The whole run is the PID 1 of a PID namespace of its own (where the host allows one: root): the checker's pidof,
# killall and /proc walk see only this run's processes, so the add-on takeover's `killall -9 cdmp_next` and `pidof
# kobs-ng` never reach, or stop because of, anything else on the machine (review of Addendum 58). [31]'s wrapper runs
# nest one more each.
# Exit code = number of failures. 97 checks in each shell (verify.sh's checker.box and checker.dash pin the count).
set -u
if [ -z "${CK_IN_NS:-}" ] && unshare -p -f --mount-proc true 2>/dev/null; then
  CK_IN_NS=1 exec unshare -p -f --mount-proc bash "$0" "$@"
fi
HERE="$(cd "$(dirname "$0")" && pwd)"; BOOT="$(cd "$HERE/../boot" && pwd)"; CK="$BOOT/mdj_checker.sh"
T=$(mktemp -d); fails=0; npass=0
pass(){ echo "  ok   $*"; npass=$((npass+1)); }; fail(){ echo "  FAIL $*"; fails=$((fails+1)); }
. "$HERE/boot_harness.sh"
# the kernel log: what the scenario wrote to $SIM/kmsg (nothing: a log without the recovery-mode lines fb00_window takes the last of). The control
# driver printk()s "!!! recovery mode asserted" at each FB00(1) and "!!! recovery mode deasserted" at each FB00(0)
# (modexample.ko; HARDWARE-ABI 0x4004FB00); the checker's fb00_window takes the last of them with the box's grep. $SIM/kmsg.afterN:
# a printk that lands right after the Nth read of this boot (appended then, so only the later reads see it); with it, $SIM/walkN
# lists the live processes carrying the stock keep-alive's cmdline at that read ([37l])
cat > "$B/dmesg" <<'EOF'
#!/bin/sh
PATH=/usr/sbin:/usr/bin:/sbin:/bin
[ $# = 0 ] || { echo "dmesg $*" >> "$SIM/trace"; exit 1; }   # (second review S3: -c clears the ring, -s cuts it: the guard reads it plain)
n=$(( $(cat "$SIM/dmesg.reads" 2>/dev/null || echo 0) + 1 )); echo "$n" > "$SIM/dmesg.reads"
[ -f "$SIM/kmsg.after$n" ] && ps -eo pid=,stat=,args= | awk '$2 !~ /^Z/ && /cdmp_next_[c]hecker/ { print $1 }' > "$SIM/walk$n"
[ -f "$SIM/kmsg" ] && cat "$SIM/kmsg"
[ -f "$SIM/kmsg.after$n" ] && { cat "$SIM/kmsg.after$n" >> "$SIM/kmsg"; mv "$SIM/kmsg.after$n" "$SIM/kmsg.landed$n"; }
exit 0
EOF
chmod 755 "$B/dmesg"
echo "[0] the emulator itself: every command in \$B is this run's own file (the seventh review's boot-4)"
# In dash mode $B/<applet> was a link to the host's binary, so a stub written with > "\$B/x" by a scenario or a cut replaced
# the host's /usr/bin/x (the container's mknod, more than once). boot_harness.sh copies them now; this pins it.
nonfile=$(find "$B" -mindepth 1 ! -type f 2>/dev/null)
if [ -z "$nonfile" ] && [ -x "$B/mknod" ] && [ -x "$B/sh" ]; then pass "\$B holds only regular files of this run (wrappers or copies, no link to a host binary): a stub written into \$B stays in \$T"
else fail "\$B holds a link or a directory (a stub written there would replace a host binary):"; echo "$nonfile" | sed 's/^/    /'; fi

echo "[1] boot parity with stock: udevtrigger, then the driver table in cdmp_next's order, the nodes, ALSA; no stick: no wait beyond 2 s"
new_sim parity; actions "0 3600 hb"
t0=$(date +%s.%N); run_ck "^start " 30; t1=$(date +%s.%N)
order=$(grep -E "^(udevtrigger|insmod)" "$SIM/trace" | sed "s|$SIM/drv/||g" | tr '\n' '|')
chk "order: udevtrigger | smscusbnet | smsc9500 TurboMode=0 | modexample (got: $order)" '[ "$order" = "udevtrigger|insmod smscusbnet.ko|insmod smsc9500.ko TurboMode=0|insmod modexample.ko|" ]'
chk "control nodes keyb 254 / vfd 253 / fbuf 252 / wheel 250 made" '[ "$(stat -c %t:%T "$SIM/dev/keyb" "$SIM/dev/vfd" "$SIM/dev/fbuf" "$SIM/dev/wheel" | tr "\n" " ")" = "fe:0 fd:0 fc:0 fa:0 " ]'
chk "ALSA node from sysfs (pcmC1D0p 116:48)" '[ "$(stat -c %t:%T "$SIM/dev/snd/pcmC1D0p" 2>/dev/null)" = "74:30" ]'
chk "no stick: 'not waiting' after the 2 s window, then the player starts" 'grep -q "no USB storage device within 2 s" "$SIM/log" && [ "$(starts)" = 1 ]'
chk "the stick mount point was cleared (umount -l) before the player started" 'grep -n "umount -l $SIM/mnt0" "$SIM/trace" >/dev/null'
chk "the checker is still running (it must never exit)" '[ "$ALIVE" = 1 ]'
dt=$(echo "$t1 - $t0" | bc); echo "        (boot to player start: ${dt} s with the 2 s no-stick window)"

echo "[2] modules already loaded: not inserted twice; [3] a missing .ko: reported, the rest continues"
new_sim loaded; printf 'smscusbnet\nsmsc9500\nmodexample\n' > "$SIM/loaded"; actions "0 3600 hb"
run_ck "^start " 30
chk "nothing re-inserted when lsmod already lists the modules" '! grep -q "^insmod" "$SIM/trace" && grep -q "modexample already loaded" "$SIM/log"'
new_sim missingko; rm -f "$SIM/drv/smsc9500.ko"; actions "0 3600 hb"
run_ck "^start " 30
chk "smsc9500.ko missing: logged; modexample still loaded; the player starts" 'grep -q "smsc9500.ko missing" "$SIM/log" && grep -q "insmod $SIM/drv/modexample.ko" "$SIM/trace" && [ "$(starts)" = 1 ]'

echo "[4-7] the hatch on a stick present at boot, written the ways people write it"
for spec in "exact:MDJ_STOCK:file" "notepad:mdj_stock.txt:file" "textedit:MDJ_STOCK.rtf:file" "folder:MDJ_STOCK:dir" "upper-ext:MDJ_STOCK.TXT:file"; do
  nm=${spec%%:*}; rest=${spec#*:}; fname=${rest%%:*}; kind=${rest#*:}
  new_sim "hatch_$nm"; add_stick sda vfat 0.3 0.6; if [ "$kind" = dir ]; then mkdir "$VOL/$fname"; else : > "$VOL/$fname"; fi; actions "0 3600 hb"
  run_ck "stock start" 30
  chk "'$fname' ($kind) -> stock app, no player started, peek unmounted" 'stocked && [ "$(starts)" = 0 ] && grep -q "umount $SIM/peek" "$SIM/trace" && grep -q "MDJ_STOCK on the stick" "$SIM/log"'
done
new_sim appledouble; add_stick sda vfat 0.3 0.6; : > "$VOL/._MDJ_STOCK"; actions "0 3600 hb"
run_ck "^start " 30
chk "macOS '._MDJ_STOCK' alone is NOT the hatch: the player starts" '! stocked && [ "$(starts)" = 1 ]'

echo "[8] a slow stick: its USB interface at 1 s, its block device at 5 s (the no-stick window is 2 s) -> waited for, hatch found"
new_sim late; add_stick sda vfat 1 5; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
run_ck "stock start" 30
chk "phase 2 entered ('a USB storage device is attached') and the hatch honoured" 'grep -q "a USB storage device is attached" "$SIM/log" && stocked && [ "$(starts)" = 0 ]'
echo "[9-13] volumes: superfloppy, NTFS, exFAT (unmountable), two sticks, stock options refused"
new_sim superfloppy; add_stick sda vfat 0.3 0.6 whole; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
run_ck "stock start" 30
chk "a whole-disk FAT volume (no partition table): hatch found" 'stocked && grep -q "mount -t vfat -o ro,shortname=winnt,utf8=1 sda " "$SIM/trace"'
new_sim ntfs; add_stick sda ntfs 0.3 0.6; : > "$VOL/mdj_stock.txt"; actions "0 3600 hb"
run_ck "stock start" 30
chk "NTFS stick (the stock app mounts NTFS too): vfat refused, ntfs ro mounted, hatch found" 'stocked && grep -q "mount -t ntfs -o ro,nls=utf8 sda1" "$SIM/trace"'
new_sim exfat; add_stick sda exfat 0.3 0.6; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
t0=$(date +%s.%N); run_ck "^start " 40; t1=$(date +%s.%N); dt=$(echo "$t1 - $t0" | bc)
chk "an exFAT stick cannot be read: once its disk is there, 2 s more (STICK_SETTLE), not the whole 6 s; then the player starts (${dt} s)" 'grep -q "no FAT/NTFS volume on it mounts" "$SIM/log" && [ "$(starts)" = 1 ] && [ "$(echo "$dt < 6" | bc)" = 1 ]'
new_sim nodisk; mkdir -p "$SIM/sys/usb/1-0:1.0"; echo 08 > "$SIM/sys/usb/1-0:1.0/bInterfaceClass"; actions "0 3600 hb"
run_ck "^start " 40
chk "a USB storage interface that never gets a disk: the full bounded wait (6 s), then the player starts — never a hang" 'grep -q "no mountable FAT/NTFS volume within 6 s" "$SIM/log" && [ "$(starts)" = 1 ]'
new_sim twosticks; add_stick sda vfat 0.3 0.6; add_stick sdb vfat 0.3 0.8; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
run_ck "stock start" 30
chk "two sticks, the hatch on the second: stock" 'stocked && [ "$(starts)" = 0 ]'
new_sim noopts; add_stick sda vfat 0.3 0.6; touch "$SIM/vol/sda1.noopts"; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
run_ck "stock start" 30
chk "a kernel refusing the stock option string: plain vfat still mounts, hatch found" 'stocked && grep -q "mount -t vfat -o ro sda1" "$SIM/trace"'

echo "[14] MDJ_NET on the stick: the LAN daemon starts once, then the player"
new_sim net; add_stick sda vfat 0.3 0.6; : > "$VOL/mdj_net"; actions "0 3600 hb"
run_ck "^start " 30
chk "netd started once with the checker's log, player log and override paths; player started" '[ "$(grep -c "netd start" "$SIM/trace")" = 1 ] && grep -q "netd start --log $SIM/log --plog $SIM/plog --override $SIM/override" "$SIM/trace" && [ "$(starts)" = 1 ]'

echo "[15-16] the player's own verdicts: rc 42 hands over; rc 43 (cannot drive the hardware) skips straight on"
new_sim rc42; actions "42 0.3 hb"
run_ck "stock start" 30
chk "rc 42 -> stock after ONE start" 'stocked && [ "$(starts)" = 1 ] && grep -q "handed over (rc 42)" "$SIM/log"'
new_sim rc43; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; actions "43 0.3 hb"
run_ck "stock start" 60      # 60 s, not 30: this path also mounts the stick rw and writes the fallback log before the stock
                             # loop; under a release run's I/O load it stalled past 30 s once (Addendum 50; it synced then)
chk "rc 43 -> stock after ONE start (no crash-loop)" 'stocked && [ "$(starts)" = 1 ] && grep -q "cannot drive this hardware" "$SIM/log"'
chk "the reason is left on the stick (MDJ/last_fallback.log) for the owner" 'grep -q "cannot drive this hardware" "$VOL/MDJ/last_fallback.log" 2>/dev/null'

echo "[16b] the hand-over note: the player writes it FIRST; it counts whatever the exit code turns out to be"
new_sim ho42; actions "ho42 0.3 hb"
run_ck "stock start" 30
chk "note + rc 42 -> stock after ONE start, the note's reason in the log" 'stocked && [ "$(starts)" = 1 ] && grep -q "handed over: mock hand-over (rc 42)" "$SIM/log"'
new_sim hosegv; actions "hosegv 0.3 hb" "0 3600 hb"
run_ck "stock start|^start .*start " 30
chk "note, then a crash in the shutdown (rc 139) -> still stock, the player is NOT restarted" 'stocked && [ "$(starts)" = 1 ] && grep -q "handed over: mock hand-over (rc 139)" "$SIM/log"'
new_sim hohang; actions "hohang 0.3 hb" "0 3600 hb"
run_ck "stock start|^start .*start " 40
chk "note, then a shutdown stuck with its heartbeat stopped: the watchdog kills it (rc 137) -> stock, not a restart" 'stocked && [ "$(starts)" = 1 ] && grep -q "stopped answering" "$SIM/log" && grep -q "handed over: mock hand-over (rc 137)" "$SIM/log"'
new_sim hostale; echo "an old note" > "$SIM/ho"; actions "segv 0.3 hb" "0 3600 hb"
run_ck "^start .*start " 30
chk "a note left from before is removed before each start: a plain crash is restarted, not taken for a hand-over" '! stocked && [ "$(starts)" = 2 ] && ! grep -q "an old note" "$SIM/log"'

echo "[17-18] crash loops: 3 early crashes, and slow crashes (each after the early window) 5x in the window"
new_sim early; actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "0 3600 hb"
run_ck "stock start" 40
chk "3 crashes within 3 s of starting -> stock" 'stocked && [ "$(starts)" = 3 ] && grep -q "crashed 3x within 3 s" "$SIM/log"'
new_sim slow; actions "segv 3.5 hb" "segv 3.5 hb" "segv 3.5 hb" "segv 3.5 hb" "segv 3.5 hb" "0 3600 hb"
run_ck "stock start" 60
chk "5 crashes, each after the early window (the old checker looped forever) -> stock" 'stocked && [ "$(starts)" = 5 ] && grep -q "5 abnormal exits within 60 s" "$SIM/log"'

echo "[19-21] hangs: the heartbeat watchdog"
new_sim hang; actions "0 60 hb2" "0 3600 hb"
run_ck "stopped answering" 40; sleep 1
chk "a player whose heartbeat stops (still running) is killed and restarted, by a checker still running" 'grep -q "stopped answering" "$SIM/log" && [ "$ALIVE" = 1 ]'
new_sim hang2; actions "0 60 hb2" "0 3600 hb"
run_ck "rc=137" 40
chk "the kill is counted as an abnormal exit (rc 137) and the player is restarted" 'grep -q "player exited rc=137" "$SIM/log"'
new_sim oldbuild; actions "0 9 nohb" "0 3600 hb"
run_ck "^exit 0 " 30
chk "a player that never made a heartbeat (an old build) is never killed; the checker still runs" 'grep -q "^exit 0 " "$SIM/mock/trace" && ! grep -q "stopped answering" "$SIM/log" && [ "$ALIVE" = 1 ]'
new_sim clean; actions "0 4 hb" "0 3600 hb"
run_ck "start .*start " 30
chk "a clean exit after the early window: restarted, nothing counted against it" '[ "$(starts)" = 2 ] && ! stocked'

echo "[21b] bring-up hold: /tmp/mdj_hold + a stopped player = no restart (single-open /dev/keyb for mdj_input_test), not a failure"
new_sim hold; actions "0 3600 hb" "0 3600 hb"
printf '( sleep 6; : > "%s/hold"; pkill -TERM -f "^%s/player" ) &\n( sleep 11; rm -f "%s/hold" ) &\n' "$SIM" "$SIM" "$SIM" >> "$SIM/hotplug.sh"
run_ck "start .*start " 40 MDJ_HOLD="$SIM/hold"
chk "stopped while held: waited (not restarted, not counted), restarted once the file went" '[ "$(starts)" = 2 ] && grep -q "not restarting it until that file is removed" "$SIM/log" && grep -q "removed: starting the player again" "$SIM/log" && ! grep -q "early exits in a row" "$SIM/log" && ! stocked'

echo "[22-26] the candidate chain: deployed override -> stick override -> baked -> stock"
new_sim override; cp "$T/mock" "$SIM/override"; actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "0 3600 hb"
run_ck "start .*/player " 40
chk "the deployed override runs first, is dropped after 3 early crashes, then the BAKED player runs" '[ "$(grep -c "^start .*/override " "$SIM/mock/trace")" = 3 ] && grep -q "^start .*/player " "$SIM/mock/trace" && [ ! -e "$SIM/override" ] && ! stocked'
new_sim ovscript; printf '#!/bin/sh\necho hi\n' > "$SIM/override"; chmod 755 "$SIM/override"; actions "0 3600 hb"
run_ck "^start " 30
chk "an override that is not an ELF for this CPU: removed, baked player runs" '[ ! -e "$SIM/override" ] && grep -q "^start .*/player " "$SIM/mock/trace" && grep -q "not a working ARM player" "$SIM/log"'
new_sim ovping; cp "$T/mock" "$SIM/override"; touch "$SIM/mock/ping_hang"; actions "0 3600 hb"
run_ck "^start " 40
chk "an override that never answers --ping: killed after 5 s, removed, baked player runs" '[ ! -e "$SIM/override" ] && grep -q "^start .*/player " "$SIM/mock/trace"'
new_sim stickov; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; cp "$T/mock" "$VOL/MDJ/mdj_player"
actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb"
run_ck "stock start" 60
chk "MDJ/mdj_player from the stick: used, dropped after 3 early crashes, then the baked player, then (3 more) stock" '[ "$(grep -c "^start .*/ramplayer " "$SIM/mock/trace")" = 3 ] && [ "$(grep -c "^start .*/player " "$SIM/mock/trace")" = 3 ] && stocked'
new_sim stickbig; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; cp "$T/mock" "$VOL/MDJ/mdj_player"; actions "0 3600 hb"
run_ck "^start " 30 MDJ_STICK_PLAYER_MAX=4096
chk "MDJ/mdj_player bigger than the RAM limit: not copied, the baked player runs" 'grep -q "the limit is 4096 bytes: not copied into RAM" "$SIM/log" && [ ! -e "$SIM/ramplayer" ] && grep -q "^start .*/player " "$SIM/mock/trace"'
new_sim stickscript; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; printf '#!/bin/sh\necho "should never run" >> "$SIM/trace"\n' > "$VOL/MDJ/mdj_player"; actions "0 3600 hb"
run_ck "^start " 30
chk "a non-player file at MDJ/mdj_player is never executed (ELF check before --ping): baked player runs" 'grep -q "not a working ARM player: ignored" "$SIM/log" && ! grep -q "should never run" "$SIM/trace" && grep -q "^start .*/player " "$SIM/mock/trace"'
new_sim noplayer; rm -f "$SIM/player"
run_ck "stock start" 30
chk "no player binary at all -> stock" 'stocked && grep -q "no player binary" "$SIM/log"'

echo "[27] the control driver is not at the stock device numbers -> our player never runs"
new_sim majors; printf '  1 mem\n254 ubi0\n253 cdmp_drv\n' > "$SIM/devices"; actions "0 3600 hb"
run_ck "stock start" 30
chk "254 belongs to someone else: stock, the player never started" 'stocked && [ "$(starts)" = 0 ] && grep -q "not risking our player" "$SIM/log"'

echo "[28] the player log cannot be written: the player still runs"
new_sim plog; actions "0 3600 hb"
run_ck "^start " 30 MDJ_PLOG="$T/plog/no/such/dir/plog"
chk "player started with its output to /dev/null" '[ "$(starts)" = 1 ]'
new_sim nolog; actions "0 3600 hb"
run_ck "^start " 30 MDJ_LOG="$T/nolog/no/such/dir/log"
chk "the checker's own log cannot be written: it carries on and starts the player" '[ "$(starts)" = 1 ] && [ "$ALIVE" = 1 ]'

echo "[29] nothing of ours stays mounted when stock starts"
new_sim stale; actions "42 0.3 hb"
run_ck "stock start" 30
chk "umount -l of the stick mount point and the peek before the stock app" 'n1=$(grep -n "umount -l $SIM/mnt0" "$SIM/trace" | tail -1 | cut -d: -f1); n2=$(grep -n "stock start" "$SIM/trace" | cut -d: -f1); [ -n "$n1" ] && [ "$n1" -lt "$n2" ]'

echo "[30] MDJ_DRYRUN reports the decision and changes nothing (the instrument image runs it)"
new_sim dry; add_stick sda vfat 0 0; ( cd "$SIM" && SIM="$SIM" MDJ_DRYRUN=1 MDJ_PLAYER_BIN="$SIM/player" MDJ_STOCK_BIN="$SIM/cdmp_next" MDJ_NETD="$SIM/netd" \
  MDJ_DRIVER="$SIM/drv/modexample.ko" MDJ_DRVDIR="$SIM/drv" MDJ_SYSSND="$SIM/syssnd" MDJ_LOG="$SIM/log" MDJ_DEVDIR="$SIM/dev" \
  MDJ_SYSBLOCK="$SIM/sys/block" MDJ_SYSUSB="$SIM/sys/usb" MDJ_PROCDEVICES="$SIM/devices" MDJ_UDEVTRIGGER="$SIM/udevtrigger" MDJ_ELF_EM='>' \
  PATH="$B" $CKSH "$CK" > "$SIM/out" 2> "$SIM/err" ); drc=$?
chk "dry run: rc 0, reports insmod/ALSA/majors/player, made no node, ran nothing" '[ $drc = 0 ] && grep -q "DRY RUN end" "$SIM/out" && grep -q "would insmod $SIM/drv/modexample.ko" "$SIM/out" && grep -q "would ensure /dev/snd/pcmC1D0p (116:48)" "$SIM/out" && grep -q "254 is cdmp_drv" "$SIM/out" && grep -q "player (baked): $SIM/player present" "$SIM/out" && grep -q "applets: every command" "$SIM/out" && [ ! -e "$SIM/dev/keyb" ] && ! grep -qE "insmod|udevtrigger|stock start" "$SIM/trace"'

echo "[31] checker_wrapper.sh (/usr/bin/cdmp_next_checker.sh in the image): if mdj_checker.sh ever ends, stock still runs"
NS=""; if unshare -p -f --mount-proc true 2>/dev/null; then NS="unshare -p -f --mount-proc"; fi
# the stock app here is the mock as an ELF named cdmp_next (a script would be invisible to a host pidof without -x, and
# the keep-alive loop would start it again and again); the player is the mock named mdj_player, as the wrapper's killall expects
wsim() { new_sim "$1"; mkdir -p "$SIM/wbin"; cp "$T/mock" "$SIM/wbin/cdmp_next"; cp "$T/mock" "$SIM/wbin/mdj_player"; }
wsim wrap_parse; printf 'echo start\nif then fi (\n' > "$SIM/broken.sh"
CK_SCRIPT="$BOOT/checker_wrapper.sh" CK_PATH="$SIM/wbin:$B" CK_NS="$NS" run_ck "stock start" 30 MDJ_CHECKER="$SIM/broken.sh"
chk "a checker with a parse error: the wrapper runs the stock keep-alive loop" 'stocked && grep -q "mdj_checker.sh ended (rc 2)" "$SIM/log"'
wsim wrap_missing
CK_SCRIPT="$BOOT/checker_wrapper.sh" CK_PATH="$SIM/wbin:$B" CK_NS="$NS" run_ck "stock start" 30 MDJ_CHECKER="$SIM/no_such_checker.sh"
chk "the checker file missing: stock" 'stocked && grep -q "mdj_checker.sh ended" "$SIM/log"'
if [ -n "$NS" ]; then
  wsim wrap_orphan; actions "0 3600 hb"; printf '#!/bin/sh\n"$SIM/wbin/mdj_player" &\nsleep 1\nexit 0\n' > "$SIM/dies.sh"
  CK_SCRIPT="$BOOT/checker_wrapper.sh" CK_PATH="$SIM/wbin:$B" CK_NS="$NS" run_ck "stock start" 30 MDJ_CHECKER="$SIM/dies.sh"
  chk "a checker that dies with a player still running: the player is stopped (SIGTERM) before the stock app starts (single-open /dev/keyb)" 'stocked && grep -q "^exit-sigterm 0 " "$SIM/mock/trace"'
else echo "  (skipped: no PID namespace here — the wrapper's killall must never reach the host's processes)"; fi
wsim wrap_normal; actions "0 3600 hb"
CK_SCRIPT="$BOOT/checker_wrapper.sh" CK_PATH="$SIM/wbin:$B" CK_NS="$NS" run_ck "^start " 30 MDJ_CHECKER="$CK"
chk "the normal boot under the wrapper: the player runs, the wrapper stays out of the way" '[ "$(starts)" = 1 ] && ! stocked && ! grep -q "mdj_checker.sh ended" "$SIM/log" && [ "$ALIVE" = 1 ]'
chk "checker and wrapper parse under the box's shell as whole files (sh -n), as the instrumentation image checks on the unit" '$CKSH -n "$CK" && $CKSH -n "$BOOT/checker_wrapper.sh"'

echo "[33-37m] add-on image mode (MDJ_FROM_RCLOCAL=1): stock owns the boot unless MDJ_PLAYER opts in; the takeover's SIGKILL and its update guard (kobs-ng, the kernel log's FB00 lines); pid 1 never signalled"
ns_txt="the add-on scenarios run in a PID namespace of their own (this run is its PID 1): the takeover's killall, pidof and /proc walk reach only this run's processes"
if [ "$$" = 1 ]; then pass "$ns_txt"; else fail "$ns_txt (PID $$: unshare -p failed or CK_IN_NS was set)"; fi
# the add-on scenarios' stand-ins and probes
keepalive(){ printf '#!/bin/sh\nwhile :; do sleep 1; done\n' > "$SIM/cdmp_next_checker.sh"; chmod 755 "$SIM/cdmp_next_checker.sh"; sh "$SIM/cdmp_next_checker.sh" & sk_pid=$!; }   # cmdline contains cdmp_next_checker
deaf_cdmp_next(){ cp "$(command -v sh)" "$SIM/cdmp_next"; "$SIM/cdmp_next" -c 'trap "" TERM; while :; do sleep 1; done' & cn_pid=$!; }   # comm cdmp_next, deaf to SIGTERM
# umount -l of the stock app's stick mount point ($MNT: the stick a running update reads from) after the trace line $1
mnt_umounts_after(){ awk -v m="$1" -v u="umount -l $SIM/mnt0" '$0 == m { s = 1 } s && $0 == u { n++ } END { print n + 0 }' "$SIM/trace"; }
# the stock flasher's FB00 calls as its stand-in logged them: as many FB00(0) as FB00(1), i.e. NAND_SECONDARY_BOOT not left set
fb00_balanced(){ [ "$(grep -c '^FB00 1$' "$SIM/trace")" = "$(grep -c '^FB00 0$' "$SIM/trace")" ]; }
wait_trace(){ local i=0; while ! grep -q "$1" "$SIM/trace" 2>/dev/null; do [ $i -ge $(($2 * 10)) ] && return 0; sleep 0.1; i=$((i + 1)); done; }
# the stock flasher (cdmp_next 0x7d03c-0x7d058) as the stock app itself, a copy of sh named cdmp_next: FB00(1) (the
# driver's two printk lines into the kernel log), sh -c "kobs-ng update -v -0 -d FILE" through the box's own sh, then
# the 1.5 s wait and FB00(0). The wait is held open here until 4 s after the takeover began, so the takeover's first
# passes land in it. SIGTERM ends the stand-in as the stock handler ends the app: FB00(0) then never comes.
flasher(){   # flasher FILE: the update file's name as the stock lister found it
  cat > "$SIM/flasher.sh" <<EOF
echo "IOCTL_SET_RECOVERY_MODE: 1" >> "$SIM/kmsg"; echo "!!! recovery mode asserted" >> "$SIM/kmsg"; echo "FB00 1" >> "$SIM/trace"
PATH="$SIM:$B" "$B/sh" -c "kobs-ng update -v -0 -d $1"; echo "flasher: the shell returned \$?" >> "$SIM/trace"
while ! grep -q "MDJ_PLAYER opted in" "$SIM/log" 2>/dev/null; do sleep 0.05; done; sleep 4
echo "IOCTL_SET_RECOVERY_MODE: 0" >> "$SIM/kmsg"; echo "!!! recovery mode deasserted" >> "$SIM/kmsg"; echo "FB00 0" >> "$SIM/trace"
while :; do sleep 1; done
EOF
  cp "$(command -v sh)" "$SIM/cdmp_next"; "$SIM/cdmp_next" "$SIM/flasher.sh" 2> "$SIM/flasher.err" & cn_pid=$!
}
# [33] no marker -> observe: the checker starts nothing dangerous and EXITS, so the stock keep-alive (inittab) runs
new_sim rcl_obs; actions "0 3600 hb"
run_ck "stock keeps the boot" 20 MDJ_FROM_RCLOCAL=1
chk "no marker: observe mode — the checker exits, starts no player, logs that stock keeps the boot" '[ "$ALIVE" = 0 ] && [ "$(starts)" = 0 ] && grep -q "add-on: stock keeps the boot" "$SIM/log" && ! grep -q "netd start" "$SIM/trace"'
# [34] MDJ_NET (empty file) -> observe + the LAN daemon, unauthenticated, and still no player
new_sim rcl_net; add_stick sda vfat 0.3 0.6; : > "$VOL/mdj_net"; actions "0 3600 hb"
run_ck "netd start" 25 MDJ_FROM_RCLOCAL=1      # the daemon's own line, not the checker's last: run_ck waits for it past the exit
chk "MDJ_NET (no token): netd started and logged NO TOKEN (it fails closed: beacon + log only), observe mode, no player" '[ "$(grep -c "netd start" "$SIM/trace")" = 1 ] && grep -q "NO TOKEN" "$SIM/log" && ! grep -q "token-file" "$SIM/trace" && [ "$(starts)" = 0 ] && [ "$ALIVE" = 0 ]'
# [35] MDJ_NET carrying a token -> netd gets --token-file and the token is written there
new_sim rcl_nettok; add_stick sda vfat 0.3 0.6; printf 'hunter2\n' > "$VOL/MDJ_NET"; actions "0 3600 hb"
run_ck "netd start" 25 MDJ_FROM_RCLOCAL=1 MDJ_NETTOKEN="$SIM/nettoken"
chk "MDJ_NET with a token: netd --token-file is passed and the token file holds the secret" 'grep -q "token-file $SIM/nettoken" "$SIM/trace" && [ "$(cat "$SIM/nettoken" 2>/dev/null)" = hunter2 ] && grep -q "a token is required" "$SIM/log"'
# [36] MDJ_PLAYER AND MDJ_STOCK -> MDJ_STOCK wins: observe, no takeover, no player
new_sim rcl_both; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; : > "$VOL/MDJ_STOCK"; actions "0 3600 hb"
run_ck "stock keeps the boot" 25 MDJ_FROM_RCLOCAL=1
chk "MDJ_PLAYER + MDJ_STOCK: MDJ_STOCK wins, observe mode, no player started" '[ "$(starts)" = 0 ] && [ "$ALIVE" = 0 ] && grep -q "MDJ_PLAYER ignored because MDJ_STOCK is present" "$SIM/log"'
# [37] MDJ_PLAYER -> takeover: the checker stops a running stock keep-alive (cmdline has cdmp_next_checker) and a
#      running cdmp_next (comm), THEN runs our player. Proof the takeover worked: the player starts and both are dead.
new_sim rcl_player; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!              # a running process whose comm IS cdmp_next
keepalive
sleep 0.3
run_ck "^start " 40 MDJ_FROM_RCLOCAL=1
chk "MDJ_PLAYER: takeover stopped the stock keep-alive and cdmp_next, then our player started" '[ "$(starts)" = 1 ] && ! kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && grep -q "stopping the stock keep-alive" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37b] the same, but the stock keep-alive and cdmp_next appear only 4 s AFTER the checker started (inittab's once-action
#       fires after rcS): "nothing to kill" must not count as "stopped" until the keep-alive has been seen (review, Addendum 50)
new_sim rcl_late; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
cp "$(command -v sleep)" "$SIM/cdmp_next"; printf '#!/bin/sh\nwhile :; do sleep 1; done\n' > "$SIM/cdmp_next_checker.sh"; chmod 755 "$SIM/cdmp_next_checker.sh"
( sleep 4; "$SIM/cdmp_next" 300 & echo $! > "$SIM/cn.pid"; ( sh "$SIM/cdmp_next_checker.sh" & echo $! > "$SIM/sk.pid" ); wait ) & late_pid=$!   # (the keep-alive orphaned: init's child, as inittab's)
run_ck "^start " 45 MDJ_FROM_RCLOCAL=1
cn_pid=$(cat "$SIM/cn.pid" 2>/dev/null); sk_pid=$(cat "$SIM/sk.pid" 2>/dev/null)
chk "MDJ_PLAYER, keep-alive 4 s late: the takeover waited for it, stopped it and cdmp_next, then our player started (no 'never appeared' warning)" '[ "$(starts)" = 1 ] && [ -n "$cn_pid" ] && ! kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && grep -q "keep-alive and cdmp_next are stopped" "$SIM/log" && ! grep -q "never appeared" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" "$late_pid" 2>/dev/null; wait "$late_pid" 2>/dev/null
# [37b2] the same with the keep-alive's parent alive and not init (the old [37b]: a subshell that waits for it). No match of the
#        walk is init's child, so the fallback stops every match (the fourth review's boot4-3: no other scenario reached it). On
#        the unit only inittab starts the loop, so its parent is init; the fallback's race is in FINDINGS Addendum 58 §1.6
new_sim rcl_late_sub; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
cp "$(command -v sleep)" "$SIM/cdmp_next"; printf '#!/bin/sh\nwhile :; do sleep 1; done\n' > "$SIM/cdmp_next_checker.sh"; chmod 755 "$SIM/cdmp_next_checker.sh"
( sleep 4; "$SIM/cdmp_next" 300 & echo $! > "$SIM/cn.pid"; sh "$SIM/cdmp_next_checker.sh" & echo $! > "$SIM/sk.pid"; wait ) & late_pid=$!   # (its parent: this subshell)
run_ck "^start " 45 MDJ_FROM_RCLOCAL=1
cn_pid=$(cat "$SIM/cn.pid" 2>/dev/null); sk_pid=$(cat "$SIM/sk.pid" 2>/dev/null)
chk "MDJ_PLAYER, keep-alive 4 s late and its parent not init: the fallback stopped it and cdmp_next, then our player started (no 'never appeared' warning)" '[ "$(starts)" = 1 ] && [ -n "$cn_pid" ] && [ -n "$sk_pid" ] && ! kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && grep -q "keep-alive and cdmp_next are stopped" "$SIM/log" && ! grep -q "never appeared" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" "$late_pid" 2>/dev/null; wait "$late_pid" 2>/dev/null
# [37c] a cdmp_next whose SIGTERM handler hangs (INIT-9: it runs printf/syslog/system from signal context): the takeover
#       gives it MDJ_TERM_GRACE s, then SIGKILL, then our player starts (it waited forever on a dark panel before, Addendum 58)
new_sim rcl_hung; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
deaf_cdmp_next; keepalive
sleep 0.3
run_ck "^start " 40 MDJ_FROM_RCLOCAL=1 MDJ_TERM_GRACE=3
chk "a cdmp_next deaf to SIGTERM: SIGKILL after the grace (3 s here), then our player started" '[ "$(starts)" = 1 ] && ! kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && grep -q "still running 3 s after SIGTERM: SIGKILL" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37d] a stock update running (kobs-ng) when the takeover starts (INIT-12: a kill between FB00 1 and FB00 0 leaves
#       NAND_SECONDARY_BOOT set): nothing is killed, no player starts, the checker steps aside (Addendum 58) and drops
#       the RAM copy of the stick's MDJ/mdj_player (no player runs this boot)
new_sim rcl_upd; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; mkdir "$VOL/MDJ"; cp "$T/mock" "$VOL/MDJ/mdj_player"; actions "0 3600 hb"
cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!
cp "$(command -v sleep)" "$SIM/kobs-ng"; "$SIM/kobs-ng" 300 & kn_pid=$!
keepalive
sleep 0.3
run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
chk "kobs-ng running at the takeover: cdmp_next and the keep-alive untouched, no player, the checker steps aside" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 0 ] && grep -q "a stock update is running: no takeover, the stock app keeps the unit" "$SIM/log"'
chk "... and the RAM copy of the stick's MDJ/mdj_player is gone when it steps aside (no player runs this boot)" '[ ! -e "$SIM/ramplayer" ]'
kill -9 "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null
# [37e] kobs-ng appearing the moment the keep-alive is stopped, cdmp_next still in its SIGTERM grace: no SIGKILL, and
#       the checker becomes the keep-alive (the stock app keeps the unit; nothing else would restart it) without
#       unmounting the stock app's stick mount, which the update reads from (review of Addendum 58)
new_sim rcl_upd_late; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; mkdir "$VOL/MDJ"; cp "$T/mock" "$VOL/MDJ/mdj_player"; actions "0 3600 hb"
deaf_cdmp_next; keepalive
cp "$(command -v sleep)" "$SIM/kobs-ng"; ( while kill -0 "$sk_pid" 2>/dev/null; do sleep 0.1; done; echo "kobs-ng starts" >> "$SIM/trace"; exec "$SIM/kobs-ng" 300 ) & kn_pid=$!   # the moment the keep-alive is stopped
sleep 0.3
run_ck "running STOCK cdmp_next" 30 MDJ_FROM_RCLOCAL=1 MDJ_TERM_GRACE=6
chk "kobs-ng once the keep-alive is stopped: no SIGKILL, cdmp_next alive, no player; the checker keeps the stock app running as its keep-alive" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 1 ] && ! grep -q "SIGKILL" "$SIM/log" && grep -q "running STOCK cdmp_next (a stock update is running: no takeover" "$SIM/log"'
chk "... the stick mount point the update reads from is left alone (no umount -l of it once kobs-ng runs; the boot's own came first) and the RAM copy of MDJ/mdj_player is gone" 'grep -q "^kobs-ng starts$" "$SIM/trace" && [ "$(mnt_umounts_after "kobs-ng starts")" = 0 ] && [ "$(grep -c "^umount -l $SIM/mnt0$" "$SIM/trace")" = 1 ] && [ ! -e "$SIM/ramplayer" ]'
kill -9 "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null
# [37f] the guard before the SIGKILL itself (review of Addendum 58): the grace is 2 s and kobs-ng first runs in the pass
#       that would send the SIGKILL -- started right after the last SIGTERM before the grace ends (the second), or once
#       $HB.term exists if that comes first; a start on $HB.term alone would race that pass by tens of ms under dash. A
#       guard on the SIGTERM branch only lets this SIGKILL through.
new_sim rcl_upd_kill; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
cp "$(command -v sh)" "$SIM/cdmp_next"; "$SIM/cdmp_next" -c "trap 'echo cdmp_next got SIGTERM >> \"$SIM/trace\"' TERM; while :; do sleep 1 & wait \$!; done" & cn_pid=$!   # deaf to SIGTERM, logs each
keepalive
cp "$(command -v sleep)" "$SIM/kobs-ng"
( while [ "$(grep -c "^cdmp_next got SIGTERM$" "$SIM/trace")" -lt 2 ] && [ ! -e "$SIM/hb.term" ]; do sleep 0.02; done
  echo "kobs-ng starts" >> "$SIM/trace"; exec "$SIM/kobs-ng" 300 ) & kn_pid=$!
sleep 0.3
run_ck "running STOCK cdmp_next|SIGKILL" 30 MDJ_FROM_RCLOCAL=1 MDJ_TERM_GRACE=2
chk "kobs-ng from the pass that sends the SIGKILL (grace 2 s): no SIGKILL, cdmp_next alive, no player; the checker runs the stock keep-alive, and leaves the stick mount alone" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && [ "$ALIVE" = 1 ] && ! grep -q "SIGKILL" "$SIM/log" && grep -q "running STOCK cdmp_next (a stock update is running: no takeover" "$SIM/log" && grep -q "^kobs-ng starts$" "$SIM/trace" && [ "$(mnt_umounts_after "kobs-ng starts")" = 0 ]'
kill -9 "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" "$kn_pid" 2>/dev/null
# [37g] the update window without kobs-ng (review of Addendum 58): the file is "cdmpnext_update_6.10 (1).gci", a browser's
#       second download; the box's sh refuses the flasher's command ("(" unexpected), so kobs-ng never runs, but FB00(1)
#       is set until FB00(0). The kernel log shows it: nothing is killed, the checker steps aside, FB00(0) still comes.
new_sim rcl_fb00_paren; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
printf '#!/bin/sh\necho "kobs-ng ran" >> "%s/trace"\n' "$SIM" > "$SIM/kobs-ng"; chmod 755 "$SIM/kobs-ng"
flasher "/tmp/0/cdmpnext_update_6.10 (1).gci"; keepalive
wait_trace "^flasher: the shell returned" 10; sleep 0.3
run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
wait_trace "^FB00 0$" 10
chk "FB00(1) in the kernel log, kobs-ng never started (the box's sh refused the name): nothing killed, no player, the checker steps aside, and FB00(0) still came" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 0 ] && grep -q "a stock update is running: no takeover, the stock app keeps the unit" "$SIM/log" && ! grep -q "kobs-ng ran" "$SIM/trace" && grep -q "^flasher: the shell returned 2$" "$SIM/trace" && grep -q "^FB00 0$" "$SIM/trace" && fb00_balanced'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37h] the 1.5 s tail: kobs-ng has run and ended, the flasher waits before FB00(0); pidof sees no kobs-ng, the kernel
#       log still shows FB00(1) alone: nothing is killed, and FB00(0) still comes
new_sim rcl_fb00_tail; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
printf '#!/bin/sh\nPATH=/usr/sbin:/usr/bin:/sbin:/bin\necho "kobs-ng starts $*" >> "%s/trace"; sleep 0.5; echo "kobs-ng ends" >> "%s/trace"\n' "$SIM" "$SIM" > "$SIM/kobs-ng"; chmod 755 "$SIM/kobs-ng"
flasher "/tmp/0/cdmpnext_update_6.10.gci"; keepalive
wait_trace "^flasher: the shell returned" 10; sleep 0.3
run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
wait_trace "^FB00 0$" 10
chk "kobs-ng ended, the 1.5 s before FB00(0): nothing killed, no player, the checker steps aside, and FB00(0) still came" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 0 ] && grep -q "a stock update is running: no takeover, the stock app keeps the unit" "$SIM/log" && grep -q "^kobs-ng ends$" "$SIM/trace" && grep -q "^FB00 0$" "$SIM/trace" && fb00_balanced'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37i] an update that completed earlier in this boot (FB00(1) then FB00(0) in the kernel log, kobs-ng gone): the
#       takeover goes ahead as in [37]
new_sim rcl_fb00_done; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
printf 'IOCTL_SET_RECOVERY_MODE: 1\n!!! recovery mode asserted\nIOCTL_SET_RECOVERY_MODE: 0\n!!! recovery mode deasserted\n' > "$SIM/kmsg"
cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!
keepalive
sleep 0.3
run_ck "^start " 40 MDJ_FROM_RCLOCAL=1
chk "FB00(1) and FB00(0) both in the kernel log (an update that completed): the takeover stops the keep-alive and cdmp_next, our player starts" '[ "$(starts)" = 1 ] && ! kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && grep -q "keep-alive and cdmp_next are stopped" "$SIM/log" && ! grep -q "stock update is running" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37j] FB00(1) the moment the keep-alive is stopped (kobs-ng not yet started), cdmp_next in its SIGTERM grace: no
#       SIGKILL, the checker becomes the keep-alive, the stick mount the update reads from is left alone
new_sim rcl_fb00_late; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
deaf_cdmp_next; keepalive
( while kill -0 "$sk_pid" 2>/dev/null; do sleep 0.1; done; echo "!!! recovery mode asserted" >> "$SIM/kmsg"; echo "FB00 1" >> "$SIM/trace" ) & fb_pid=$!
sleep 0.3
run_ck "running STOCK cdmp_next" 30 MDJ_FROM_RCLOCAL=1 MDJ_TERM_GRACE=6
chk "FB00(1) once the keep-alive is stopped: no SIGKILL, cdmp_next alive, no player; the checker keeps the stock app running as its keep-alive, the stick mount left alone" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && ! kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 1 ] && ! grep -q "SIGKILL" "$SIM/log" && grep -q "running STOCK cdmp_next (a stock update is running: no takeover" "$SIM/log" && grep -q "^FB00 1$" "$SIM/trace" && [ "$(mnt_umounts_after "FB00 1")" = 0 ]'
kill -9 "$cn_pid" "$sk_pid" "$fb_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" "$fb_pid" 2>/dev/null
# [37k] an earlier update's FB00(1) line gone from the kernel's ring, its FB00(0) line still there, and a new FB00(1): the
#       log reads "deasserted ... asserted". Counting the two kinds read that as closed (1 = 1, and the takeover killed);
#       the guard's one read takes the last line: open, so nothing is killed and the checker steps aside (second review S18)
new_sim rcl_fb00_evicted; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
printf '%s\n' "!!! recovery mode deasserted" "usb 1-1: new high speed USB device number 3 using fsl-ehci" "!!! recovery mode asserted" > "$SIM/kmsg"
cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!       # ends at the first SIGTERM, as the stock app
keepalive
sleep 0.3
run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
chk "an earlier update's FB00(1) line evicted, its FB00(0) kept, a new FB00(1): the window reads open, nothing killed, no player, the checker steps aside" '[ "$(starts)" = 0 ] && kill -0 '"$cn_pid"' 2>/dev/null && kill -0 '"$sk_pid"' 2>/dev/null && [ "$ALIVE" = 0 ] && grep -q "a stock update is running: no takeover, the stock app keeps the unit" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [37l] a REAL fork of the stock keep-alive listed before it in the /proc walk: the stock loop's backquote child (it carries the
#       loop's cmdline until it execs pidof), and FB00(1) right after the guard's first read. Whatever the order, the update
#       must end with exactly one cdmp_next and one keep-alive loop: the stock one, or this script's in its place, never both,
#       and nothing started by the stock loop. The checker leaves the forks alone while init's child lives, so its first guard
#       read is at the keep-alive, which it stops before the update shows; the update then makes it the keep-alive, as in [37j].
#       Before (the third review): the guard ran at the fork, the fork was killed, the window opened at the keep-alive, the
#       checker stepped aside, and the live stock loop, its backquote emptied, started a second cdmp_next at once (the second
#       review's S22, before it: the fork's kill counted as the keep-alive's, two loops). The stand-in is the stock loop, its
#       backquote child kept 10 s so the walk meets it; ns_last_pid gives the keep-alive PID 99, so its children sort first.
#       A try counts only if, at the guard's first read, a fork that sorts before the keep-alive and the keep-alive itself
#       were both alive ($SIM/walk1; the fourth review's boot4-9: a guard read alone did not show that the walk met a fork).
#       A try that does not count is cleared whole before the next, which gets a box of its own: every process carrying the
#       loop's cmdline, its orphaned forks included, and every cdmp_next (boot4-2: a fork left from one try was init's child
#       in the next, and the tree's checker failed)
ka_fork_clear(){ local i=0 left; [ "$$" = 1 ] || return 0       # (only in this run's own PID namespace: never the host's)
  while [ $i -lt 50 ]; do
    left=$(ps -eo pid=,stat=,comm=,args= | awk '$2 !~ /^Z/ && ($3 == "cdmp_next" || /cdmp_next_[c]hecker/) { print $1 }')
    [ -z "$left" ] && return 0; kill -9 $left 2>/dev/null; sleep 0.1; i=$((i + 1))
  done; }
reached=""; tries=0; ncn=""; loops=""
while [ $tries -lt 3 ] && [ -z "$reached" ]; do
  tries=$((tries + 1))
  new_sim rcl_ka_fork$tries; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
  cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!       # the stock app, running the update
  cat > "$SIM/cdmp_next_checker.sh" <<EOK
first_start=0
while true
do
    if [ "\`sleep 10 > /dev/null 2>&1; pidof -s cdmp_next\`" ]
    then
        sleep 0.1
    else
        if [ "\$first_start" = "1" ]; then first_start=0; else echo "1" > "$SIM/program_was_reboot"; fi
        echo "keep-alive starts cdmp_next" >> "$SIM/trace"
        "$SIM/cdmp_next" 300 &
    fi
done
EOK
  echo 98 > /proc/sys/kernel/ns_last_pid 2>/dev/null
  $CKSH "$SIM/cdmp_next_checker.sh" & sk_pid=$!                                   # init's child (this run is PID 1), as inittab's
  sleep 0.5
  kids=$(for d in /proc/[0-9]*; do read -r a b c pp rest < $d/stat 2>/dev/null; [ "$pp" = "$sk_pid" ] && grep -q cdmp_next_checker $d/cmdline 2>/dev/null && echo ${d#/proc/}; done)
  first=$(printf '%s\n' $kids "$sk_pid" | LC_ALL=C sort | head -1)
  if [ -n "$kids" ] && [ "$first" != "$sk_pid" ]; then
    echo "!!! recovery mode asserted" > "$SIM/kmsg.after1"
    run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
    f1=$(LC_ALL=C sort "$SIM/walk1" 2>/dev/null | head -1)                          # the walk's order: /proc's names, sorted as strings
    if [ -f "$SIM/kmsg.landed1" ] && [ -n "$f1" ] && [ "$f1" != "$sk_pid" ] && grep -qx "$sk_pid" "$SIM/walk1"; then
      reached=1; i=0
      while [ $i -lt 120 ] && s=$(ps -o stat= -p "$f1" 2>/dev/null) && [ -n "$s" ] && [ "${s#Z}" = "$s" ]; do sleep 0.1; i=$((i + 1)); done
      sleep 0.5                                                                     # that fork's sleep has ended: pidof, or (killed) a new cdmp_next
      ncn=$(for d in /proc/[0-9]*; do read -r a b c pp rest < $d/stat 2>/dev/null; [ "$b" = "(cdmp_next)" ] && echo x; done | grep -c x)
      loops=$( (kill -0 "$sk_pid" 2>/dev/null && echo x; [ "$ALIVE" = 1 ] && grep -q "running STOCK cdmp_next" "$SIM/log" && echo x) | grep -c x)
    fi
  fi
  [ -n "$reached" ] || { kill -9 "$sk_pid" "$cn_pid" 2>/dev/null; wait "$sk_pid" "$cn_pid" 2>/dev/null; ka_fork_clear; }
done
chk "a real fork of the keep-alive listed first, FB00(1) after the guard's first read: the update keeps its cdmp_next and ends with exactly one cdmp_next and one keep-alive loop (the stock one or the checker's), none started by the stock loop, no player" '[ -n "$reached" ] && [ "$ncn" = 1 ] && [ "$loops" = 1 ] && kill -0 '"$cn_pid"' 2>/dev/null && ! grep -q "^keep-alive starts cdmp_next$" "$SIM/trace" && [ "$(starts)" = 0 ] && grep -q "a stock update is running" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null; ka_fork_clear
# [37m] the eighth review's boot-6: when no match of the keep-alive walk is init's child, the walk stops every match, and only
#       pid 1's argv kept pid 1 out of that list -- an argv that is not ours (the kernel hands init the boot arguments it does
#       not know), while BusyBox init's SIGTERM handler reboots the unit. The checker runs here in a PID namespace of its own
#       whose pid 1 is a stand-in init: cdmp_next_checker in its argv, and handlers that log each signal BusyBox init acts on.
#       (This run's own pid 1, bash without a handler, would drop a SIGTERM unseen: the kernel delivers a signal to a
#       namespace's init only through a handler.) The keep-alive, its child, comes 4 s after the takeover began, with
#       cdmp_next and a decoy (a match whose parent is late.sh, not init), so the walk's passes before it list pid 1 alone,
#       and once it is gone pid 1 and the decoy, then pid 1 alone: the fallback takes them. The keep-alive, cdmp_next (a
#       copy of sh, as in [37f]) and the decoy each log the TERM they get. The narrow review's boot-1 (2026-11-14): with the
#       checker's own 'stopped' line alone, a guard that counted pid 1 as the keep-alive seen passed (it starts our player
#       before the keep-alive exists), and so did a `break` in place of its `continue` (the glob lists /proc/1 first, so
#       the decoy after it is never stopped). Not pinned: pid 1 during an update, which no scenario lists while one runs
#       (a skip moved after the update guard, or one that also counts pid 1 as the keep-alive killed, passes).
new_sim rcl_pid1; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
cp "$(command -v sh)" "$SIM/cdmp_next"
printf '#!/bin/sh\ntrap "echo keep-alive got TERM >> %s/trace; exit 0" TERM\nwhile :; do sleep 1 & wait $!; done\n' "$SIM" > "$SIM/cdmp_next_checker.sh"; chmod 755 "$SIM/cdmp_next_checker.sh"
cat > "$SIM/late.sh" <<EOF
#!/bin/sh
while ! grep -q "MDJ_PLAYER opted in" "$SIM/log" 2>/dev/null; do sleep 0.1; done; sleep 4
"$SIM/cdmp_next" -c 'trap "echo cdmp_next got TERM >> $SIM/trace; exit 0" TERM; while :; do sleep 1 & wait \$!; done' &
( sh "$SIM/cdmp_next_checker.sh" & )
sh -c 'trap "echo decoy got TERM >> $SIM/trace; exit 0" TERM; while :; do sleep 1 & wait \$!; done' cdmp_next_checker_decoy &
wait
EOF
cat > "$SIM/init" <<EOF
#!/bin/sh
for s in TERM USR1 USR2 INT HUP QUIT; do trap "echo 'pid 1 got SIG\$s' >> '$SIM/trace'" \$s; done
[ \$\$ = 1 ] && grep -q cdmp_next_checker /proc/1/cmdline && echo "pid 1: the stand-in init, cdmp_next_checker in its argv" >> "$SIM/trace"
shift; "\$@" & ck=\$!
"$SIM/late.sh" &
while :; do wait \$ck; rc=\$?; kill -0 \$ck 2>/dev/null || exit \$rc; done
EOF
chmod 755 "$SIM/late.sh" "$SIM/init"
CK_NS="unshare -p -f --mount-proc $SIM/init cdmp_next_checker" run_ck "^start " 45 MDJ_FROM_RCLOCAL=1   # (the stand-in init runs the checker)
chk "pid 1 carrying cdmp_next_checker in its argv, the keep-alive its child 4 s after the takeover began, with cdmp_next and a decoy whose parent is not init, so the walk's fallback lists pid 1 alone before the keep-alive, and once it is gone pid 1 and the decoy, then pid 1 alone: pid 1 is never signalled (the stand-in init logs SIGTERM, which BusyBox init answers with a reboot, and SIGUSR1/2, SIGINT, SIGHUP, SIGQUIT), and our player starts" 'grep -q "^pid 1: the stand-in init, cdmp_next_checker in its argv$" "$SIM/trace" && ! grep -q "^pid 1 got SIG" "$SIM/trace" && [ "$(starts)" = 1 ]'
chk "... and the takeover ends as it does without that argv: the keep-alive (init's child), cdmp_next and the decoy (listed after pid 1) each got the takeover's TERM, as each logs it (so pid 1 never counted as the keep-alive seen, and the walk went on past it), two clean passes with pid 1 still listed, our player started, no WARNING" '[ "$(starts)" = 1 ] && [ "$ALIVE" = 1 ] && grep -q "^keep-alive got TERM$" "$SIM/trace" && grep -q "^cdmp_next got TERM$" "$SIM/trace" && grep -q "^decoy got TERM$" "$SIM/trace" && grep -q "keep-alive and cdmp_next are stopped" "$SIM/log" && ! grep -q "WARNING" "$SIM/log"'
# [38]-[38f] MDJ/last_fallback.log (boot-1 of Addendum 58's sixth and seventh reviews). mdj_player mounts the stick MS_RDONLY on
#      $MNT (stick_try_mount) and a crash leaves it; the kernel keeps one superblock per device (the mount stub models it:
#      [38s]), so save_fallback_log's rw mount of the same device got EBUSY and the log was LOST (the sixth review): the checker
#      detaches $MNT (umount -l) first, which works unless another process still holds that mount. The seventh: the log is
#      APPENDED, never rewritten (a rewrite frees the old chain: S1's pull window), nothing once it holds 1 MiB, nothing on a
#      stick with MDJ_READONLY* in its root, and the read-write mount only for an append. ro_player: the baked player is a
#      script that mounts the stick read-only on $MNT (and says so once the stub holds it), then runs the mock.
ro_player(){ cat > "$SIM/player" <<EOP
#!/bin/sh
mount -t vfat -o ro,noatime,utf8 "$SIM/nodes/sda1" "$SIM/mnt0" && echo "player: the stick held read-only on mnt0" >> "$SIM/trace"
exec "$T/mock" "\$@"
EOP
  chmod 755 "$SIM/player"; }
# an earlier boot's record in $1, padded to $2 bytes (it ends in a newline)
earlier_record(){ printf "mdj_checker gave the unit to the stock app: an earlier boot's give-up\n---- checker log ----\n---- player log ----\n" > "$1"
  head -c $(( $2 - $(stat -c %s "$1") - 1 )) /dev/zero | tr '\0' x >> "$1"; echo >> "$1"; }
# $2 holds $1 byte for byte, then ONE record more, whose first line is the reason line for $3
appended_after(){ local n; n=$(stat -c %s "$1"); [ "$(stat -c %s "$2" 2>/dev/null || echo 0)" -gt "$n" ] && cmp -s -n "$n" "$1" "$2" &&
  [ "$(tail -c +$((n + 1)) "$2" | head -1)" = "mdj_checker gave the unit to the stock app: $3" ] &&
  [ "$(tail -c +$((n + 1)) "$2" | grep -c "^mdj_checker gave the unit to the stock app: ")" = 1 ]; }
# [38]'s precondition in the trace (boot-2): the player's three read-only mounts of sda1 on mnt0, each held, and after the last
# of them the detach, then the rw mount
held_detached_rw(){ awk -v h="player: the stick held read-only on mnt0" -v d="umount -l $SIM/mnt0" -v w="mount -t vfat -o rw,shortname=winnt,utf8=1 sda1 $SIM/peek" '
  $0 == h { nh++; dl = 0; wl = 0; next } nh && !dl && $0 == d { dl = NR; next } dl && !wl && $0 == w { wl = NR } END { exit !(nh == 3 && dl && wl) }' "$SIM/trace"; }
rw_mounts(){ grep -c "^mount -t [a-z]* -o rw" "$SIM/trace"; }
vol_sum(){ (cd "$VOL" && find . -printf '%y %p %s\n' | LC_ALL=C sort && find . -type f -exec md5sum {} + | LC_ALL=C sort); }
reboot_sim(){ : > "$SIM/trace"; : > "$SIM/log"; : > "$SIM/mock/trace"; : > "$SIM/loaded"; rm -f "$SIM/plog" "$SIM"/held.* "$SIM"/rw.*; rm -rf "$SIM"/sys/block/* "$SIM"/sys/usb/*; }   # the next boot, the stick kept
# [38s] the mount stub's model itself, driven directly: [38] stands on it, and had it drifted [38] would pass a checker without
#       the detach (boot-2). A read-write mount of a node held read-only elsewhere is refused (EBUSY), a second read-only one
#       shares it, read-write stays refused while one read-only mount is left and works once none is, and a read-only mount
#       beside that read-write one is refused too (the stock app's rw mount beside a leftover peek: unpeek()).
new_sim stub_ebusy; mkdir -p "$SIM/vol/sda1" "$SIM/other"; echo vfat > "$SIM/vol/sda1.fstype"; mknod "$SIM/nodes/sda1" b 8 1
stub_mount(){ SIM="$SIM" "$B/mount" -t vfat -o "$1" "$SIM/nodes/sda1" "$SIM/$2" > /dev/null 2>&1; echo $?; }
s1=$(stub_mount ro mnt0); s2=$(stub_mount rw peek); s3=$(stub_mount ro other); SIM="$SIM" "$B/umount" -l "$SIM/mnt0"
s4=$(stub_mount rw peek); SIM="$SIM" "$B/umount" "$SIM/other"; s5=$(stub_mount rw peek); s6=$(stub_mount ro other); SIM="$SIM" "$B/umount" "$SIM/peek"
chk "the mount stub's one superblock per device: rw beside a ro mount refused (EBUSY), a second ro shared, rw refused while one ro is left and fine once none is, ro beside rw refused (got $s1 $s2 $s3 $s4 $s5 $s6)" '[ "$s1 $s2 $s3 $s4 $s5 $s6" = "0 1 0 1 0 1" ] && [ "$(grep -c " EBUSY " "$SIM/trace")" = 3 ]'
# [38] the crash loop of a player that left the stick mounted read-only, on a stick whose MDJ/last_fallback.log already holds an
#      earlier boot's record one byte under the cap: the new record follows it, the old one kept byte for byte (a rewrite lost it)
new_sim fallback_ro; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; ro_player
earlier_record "$VOL/MDJ/last_fallback.log" 1048575; cp "$VOL/MDJ/last_fallback.log" "$SIM/flog.before"
actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "0 3600 hb"
run_ck "stock start" 60      # 60 s, like [15-16]: this path mounts rw and writes the log before the stock loop
chk "a crashed player's read-only mount of the stick on \$MNT (in the trace: its three mounts held, then the detach, then the rw mount, no EBUSY) does not block the fallback log: 3 crashes -> stock, the record APPENDED, from its reason line, after an earlier boot's one byte under the 1 MiB cap, which stays byte for byte" 'stocked && [ "$(starts)" = 3 ] && grep -q "crashed 3x" "$SIM/log" && held_detached_rw && ! grep -q " EBUSY " "$SIM/trace" && appended_after "$SIM/flog.before" "$VOL/MDJ/last_fallback.log" "crashed 3x within 3 s of starting"'
# [38b] the same crash loop on a stick with Notepad's MDJ_READONLY.txt in its root: nothing written -- no read-write mount of it at
#       all, the volume as it was (BRINGUP: such a stick "is never written"; the seventh review found the log written to it)
new_sim fallback_rdonly; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; : > "$VOL/MDJ_READONLY.txt"; ro_player; vol_sum > "$SIM/vol.before"
actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "0 3600 hb"
run_ck "stock start" 60
chk "MDJ_READONLY.txt in the stick root, the same crash loop: stock, no read-write mount of the stick at all, no MDJ/last_fallback.log, the volume as it was" 'stocked && [ "$(starts)" = 3 ] && [ "$(grep -c "^player: the stick held read-only on mnt0$" "$SIM/trace")" = 3 ] && [ "$(rw_mounts)" = 0 ] && [ ! -e "$VOL/MDJ/last_fallback.log" ] && vol_sum | cmp -s - "$SIM/vol.before" && grep -q "MDJ_READONLY on the stick: no MDJ/last_fallback.log" "$SIM/log"'
# [38c] a log already AT the cap (exactly 1 MiB; [38] appends at one byte less): nothing appended, no read-write mount, stock
new_sim fallback_cap; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; earlier_record "$VOL/MDJ/last_fallback.log" 1048576; vol_sum > "$SIM/vol.before"
actions "43 0.3 hb"
run_ck "stock start" 60
chk "MDJ/last_fallback.log at the 1 MiB cap (1,048,576 bytes): rc 43 -> stock, nothing appended, no read-write mount (the volume as it was), the cap in the checker's log" 'stocked && [ "$(starts)" = 1 ] && [ "$(rw_mounts)" = 0 ] && vol_sum | cmp -s - "$SIM/vol.before" && grep -q "MDJ/last_fallback.log holds 1048576 bytes, the cap is 1048576: nothing appended" "$SIM/log"'
# [38d] two give-ups on one stick, a boot each: rc 43, then the control driver at a foreign major (no player starts). The second
#       record follows the first, which stays byte for byte (a rewrite kept only the last)
new_sim fallback_twice; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; actions "43 0.3 hb"
run_ck "stock start" 60
first=""; appended_after /dev/null "$VOL/MDJ/last_fallback.log" "cannot drive this hardware (rc 43)" && first=1 && cp "$VOL/MDJ/last_fallback.log" "$SIM/flog.boot1"
said1=""; [ -e "$SIM/plog" ] && grep -q "appended to MDJ/last_fallback.log on the stick" "$SIM/log" && ! grep -q "could not append" "$SIM/log" && said1=1   # (boot 1's log, with a player log)
reboot_sim; printf '  1 mem\n254 ubi0\n253 cdmp_drv\n' > "$SIM/devices"
run_ck "stock start" 60
chk "two give-ups on one stick, a boot each (rc 43, then a foreign 254 major): the second record appended, from its reason line, after the first, which stays byte for byte" '[ -n "$first" ] && stocked && [ "$(starts)" = 0 ] && grep -q "not risking our player" "$SIM/log" && appended_after "$SIM/flog.boot1" "$VOL/MDJ/last_fallback.log" "control driver not at 254 in $SIM/devices"'
chk "... and the checker's log says 'appended' after each, never 'could not append' (the eighth review's boot-1): the second give-up came before any player log existed (the driver-majors hand-back), where an append status taken from the record's last cat, that of the absent player log, said it could not" '[ -n "$said1" ] && [ ! -e "$SIM/plog" ] && appended_after "$SIM/flog.boot1" "$VOL/MDJ/last_fallback.log" "control driver not at 254 in $SIM/devices" && grep -q "appended to MDJ/last_fallback.log on the stick" "$SIM/log" && ! grep -q "could not append" "$SIM/log"'
# [38e] the stick swapped during the run for one with MDJ_READONLY in its root (it comes back as the same node, and the boot's peek
#       saw no marker): the give-up looks again, read-only, first -- no read-write mount, nothing written
new_sim fallback_swap; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; ro_player
printf '( while ! grep -q "^start " "%s/mock/trace" 2>/dev/null; do sleep 0.1; done; : > "%s/MDJ_READONLY" ) &\n' "$SIM" "$VOL" >> "$SIM/hotplug.sh"
actions "segv 0.3 hb" "segv 0.3 hb" "segv 0.3 hb" "0 3600 hb"
run_ck "stock start" 60
chk "MDJ_READONLY on the stick only after the boot's peek (a swap: the same node): the crash loop's give-up looks again first -- stock, no read-write mount, no MDJ/last_fallback.log" 'stocked && [ "$(starts)" = 3 ] && [ -e "$VOL/MDJ_READONLY" ] && [ "$(rw_mounts)" = 0 ] && [ ! -e "$VOL/MDJ/last_fallback.log" ] && grep -q "MDJ_READONLY on the stick: no MDJ/last_fallback.log" "$SIM/log"'
# [38f] MDJ_READONLY on one volume the boot's peek examined, the MDJ folder on another (two sticks; the log would go to the last
#       one examined, which the give-up's look finds clean): the boot's flag alone stops it -- nothing written to either
new_sim fallback_two; add_stick sda vfat 0.3 0.6; : > "$VOL/mdj_readonly"; add_stick sdb vfat 0.3 0.6; mkdir "$VOL/MDJ"; actions "43 0.3 hb"
run_ck "stock start" 60
chk "mdj_readonly on the first stick, the MDJ folder on the second (both examined at boot): rc 43 -> stock, no read-write mount, no MDJ/last_fallback.log" 'stocked && [ "$(starts)" = 1 ] && grep -q "stick looked at: sda1 sdb1" "$SIM/log" && [ "$(rw_mounts)" = 0 ] && [ ! -e "$VOL/MDJ/last_fallback.log" ] && grep -q "MDJ_READONLY on the stick: no MDJ/last_fallback.log" "$SIM/log"'
# [38g] the eighth review's boot-1: the append itself fails. Here the MDJ folder is gone between the give-up's read-only look and
#       its read-write mount (a pull or a swap; read-only media mounted read-write, or a full stick when the log must be
#       created, fail the same redirection). The append's 2>/dev/null came after its >>, so the shell's own "can't create"
#       reached the console, and the log said "appended" regardless. A mount wrapper takes MDJ off the volume at the rw mount.
new_sim fallback_gone; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; actions "43 0.3 hb"
mkdir -p "$SIM/wbin"; printf '#!/bin/sh\ncase "$*" in *"-o rw,"*) rm -rf "%s/MDJ";; esac\nexec "%s/mount" "$@"\n' "$VOL" "$B" > "$SIM/wbin/mount"; chmod 755 "$SIM/wbin/mount"
CK_PATH="$SIM/wbin:$B" run_ck "stock start" 60
chk "the append fails (the MDJ folder gone at the read-write mount): the shell's own error does not reach the console (2>/dev/null before >>: nothing on the checker's stderr names MDJ/last_fallback.log)" '[ "$(rw_mounts)" = 1 ] && [ ! -e "$VOL/MDJ" ] && ! grep -q "last_fallback.log" "$SIM/err"'
chk "... and the checker's log says it could not append, never that it appended; nothing written; rc 43 -> stock" 'stocked && [ "$(starts)" = 1 ] && grep -q "could not append to MDJ/last_fallback.log" "$SIM/log" && ! grep -q "appended to MDJ/last_fallback.log" "$SIM/log" && [ ! -e "$VOL/MDJ/last_fallback.log" ]'
# [38h] boot-1 on a full stick: the log's open succeeds and every write fails (ENOSPC) -- here the log is /dev/full from the
#       read-write mount on. The player log is empty (the mock prints nothing), so the record's last write is the player log's
#       header: an append status taken from the record's last cat, or from a cat run after that header failed, claims the
#       append (the eighth review's verifier, its cases B and E).
#       Not pinned: the player-log half of the append status, a stick that fills during the player log (a status that
#       leaves out the player log's own write passes every check).
new_sim fallback_full; add_stick sda vfat 0.3 0.6; mkdir "$VOL/MDJ"; actions "43 0.3 hb"
mkdir -p "$SIM/wbin"; printf '#!/bin/sh\n"%s/mount" "$@" || exit\ncase "$*" in *"-o rw,"*) for d; do :; done; ln -s /dev/full "$d/MDJ/last_fallback.log";; esac\n' "$B" > "$SIM/wbin/mount"; chmod 755 "$SIM/wbin/mount"
CK_PATH="$SIM/wbin:$B" run_ck "stock start" 60
chk "a full stick (the log's open succeeds and every write fails: /dev/full at the read-write mount; the player log empty): the checker's log says it could not append, never that it appended; nothing on the console; rc 43 -> stock" 'stocked && [ "$(starts)" = 1 ] && [ "$(rw_mounts)" = 1 ] && [ -e "$SIM/plog" ] && [ ! -s "$SIM/plog" ] && grep -q "could not append to MDJ/last_fallback.log" "$SIM/log" && ! grep -q "appended to MDJ/last_fallback.log" "$SIM/log" && ! grep -q "last_fallback.log" "$SIM/err"'
# [39] boot-3 (Addendum 58's sixth review): the SHIPPED timing (TERM_GRACE 8 s inside TAKEOVER_WAIT 20 s), pinned at the
#      defaults -- every [37c]-style SIGKILL scenario sets MDJ_TERM_GRACE, so none runs the shipped 8 s. A cdmp_next deaf
#      to SIGTERM must get the SIGKILL before the 20 s deadline (no "WARNING still saw ..."), then our player starts; a
#      checker whose default grace is at or over TAKEOVER_WAIT fails here (the dark-panel INIT-9 regression).
new_sim x1_defaults; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
deaf_cdmp_next; keepalive; sleep 0.3
run_ck "^start " 40 MDJ_FROM_RCLOCAL=1       # NOTE: no MDJ_TERM_GRACE -> the shipped default of 8 s
chk "defaults (no MDJ_TERM_GRACE): SIGKILL after the shipped 8 s grace, our player started, no deadline WARNING" '[ "$(starts)" = 1 ] && ! kill -0 '"$cn_pid"' 2>/dev/null && grep -q "still running 8 s after SIGTERM: SIGKILL" "$SIM/log" && ! grep -q "WARNING" "$SIM/log"'
kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null
# [40], [40b] critic-2 (Addendum 58's sixth review): the ppid parse (mdj_checker.sh, the field after the LAST ") ") is
#   pinned by no test -- no process in the other scenarios has a blank in its name, so review58c's blank split
#   (read -r _ _ _ ppid) reads the same parent there and a revert would pass the gate. These run the stock keep-alive
#   loop under a copy of the shell whose NAME has blanks, so the keep-alive AND its backquote fork carry a comm with a
#   blank. Same shape as [37l] (a real fork listed first, FB00(1) after the guard's first read; the update must end with
#   exactly one cdmp_next and one loop), but the blank split goes wrong on that comm:
#     'a b 1 c' -> it reads the comm's "1" as the ppid, takes the FORK for init's child and kills it while the keep-alive
#                  loop lives; the loop then starts a second cdmp_next (the third review's boot-6 / the boot-1 class)
#     'k a'     -> a two-word name: it reads the state field, MISSES the keep-alive, so no match is init's child and the
#                  walk falls back to killing every match, the fork included -> a second cdmp_next
#   [40c] (the seventh review's boot-3): neither name holds ") ", so the first and the last ") " are the same there and a parse
#   keyed off the FIRST one (kst=${kst#*) }) passed all of them. The third review's own boot-6 example does:
#     'x) S 1 (y' -> the first ") " leaves "S 1 (y) S <ppid> ...": it reads the "1" as the fork's ppid, as 'a b 1 c' does
#   (ka_fork_clear is the [37l] helper defined above.)
ka_fork_blank() {   # $1 shell name (a copy of sh runs the keep-alive; its basename is the comm); $2 new_sim label; $3 chk text
  local shname=$1 label=$2 desc=$3
  reached=""; tries=0; ncn=""; loops=""
  while [ $tries -lt 3 ] && [ -z "$reached" ]; do
    tries=$((tries + 1))
    new_sim "$label$tries"; add_stick sda vfat 0.3 0.6; : > "$VOL/MDJ_PLAYER"; actions "0 3600 hb"
    cp "$(command -v sleep)" "$SIM/cdmp_next"; "$SIM/cdmp_next" 300 & cn_pid=$!
    cat > "$SIM/cdmp_next_checker.sh" <<EOK
first_start=0
while true
do
    if [ "\`sleep 10 > /dev/null 2>&1; pidof -s cdmp_next\`" ]
    then
        sleep 0.1
    else
        if [ "\$first_start" = "1" ]; then first_start=0; else echo "1" > "$SIM/program_was_reboot"; fi
        echo "keep-alive starts cdmp_next" >> "$SIM/trace"
        "$SIM/cdmp_next" 300 &
    fi
done
EOK
    cp "$(command -v sh)" "$SIM/$shname"       # a copy of the HOST's sh (dash, in both modes: only the checker runs under the
                                               # box's ash, unlike [37l]'s $CKSH loop) whose basename (comm) has a blank
    echo 98 > /proc/sys/kernel/ns_last_pid 2>/dev/null
    "$SIM/$shname" "$SIM/cdmp_next_checker.sh" & sk_pid=$!     # init's child (this run is PID 1), as inittab's; comm has a blank
    sleep 0.5
    # its fork (the backquote child), found by the ROBUST ppid parse -- the naive field-4 read breaks on a blank comm
    kids=$(for d in /proc/[0-9]*; do st=$(cat $d/stat 2>/dev/null); pp=${st##*) }; pp=${pp#* }; pp=${pp%% *}; [ "$pp" = "$sk_pid" ] && grep -q cdmp_next_checker $d/cmdline 2>/dev/null && echo ${d#/proc/}; done)
    first=$(printf '%s\n' $kids "$sk_pid" | LC_ALL=C sort | head -1)
    if [ -n "$kids" ] && [ "$first" != "$sk_pid" ]; then
      echo "!!! recovery mode asserted" > "$SIM/kmsg.after1"
      run_ck "a stock update is running" 30 MDJ_FROM_RCLOCAL=1
      f1=$(LC_ALL=C sort "$SIM/walk1" 2>/dev/null | head -1)
      if [ -f "$SIM/kmsg.landed1" ] && [ -n "$f1" ] && [ "$f1" != "$sk_pid" ] && grep -qx "$sk_pid" "$SIM/walk1"; then
        reached=1; i=0
        while [ $i -lt 120 ] && s=$(ps -o stat= -p "$f1" 2>/dev/null) && [ -n "$s" ] && [ "${s#Z}" = "$s" ]; do sleep 0.1; i=$((i + 1)); done
        sleep 0.5
        ncn=$(for d in /proc/[0-9]*; do read -r a b c pp rest < $d/stat 2>/dev/null; [ "$b" = "(cdmp_next)" ] && echo x; done | grep -c x)
        loops=$( (kill -0 "$sk_pid" 2>/dev/null && echo x; [ "$ALIVE" = 1 ] && grep -q "running STOCK cdmp_next" "$SIM/log" && echo x) | grep -c x)
      fi
    fi
    [ -n "$reached" ] || { kill -9 "$sk_pid" "$cn_pid" 2>/dev/null; wait "$sk_pid" "$cn_pid" 2>/dev/null; ka_fork_clear; }
  done
  chk "$desc" '[ -n "$reached" ] && [ "$ncn" = 1 ] && [ "$loops" = 1 ] && kill -0 '"$cn_pid"' 2>/dev/null && ! grep -q "^keep-alive starts cdmp_next$" "$SIM/trace" && [ "$(starts)" = 0 ] && grep -q "a stock update is running" "$SIM/log"'
  kill -9 "$cn_pid" "$sk_pid" 2>/dev/null; wait "$cn_pid" "$sk_pid" 2>/dev/null; ka_fork_clear
}
ka_fork_blank "a b 1 c" rcl_ka_blankfork "a fork named with a blank ('a b 1 c') carrying the keep-alive's cmdline, the keep-alive (init's child) alive: the ppid parse keys off the last ') ' and leaves the fork alone, so the update keeps one cdmp_next and one loop (review58c's blank split reads the comm's '1' as the ppid, kills the fork, and the stock loop starts a second cdmp_next)"
ka_fork_blank "k a" rcl_ka_blankka "the stock keep-alive run by a shell whose name has a blank: the ppid parse still finds it is init's child and stops it alone, one cdmp_next and one loop (the blank split reads the state field, misses the keep-alive, and the kill-every-match fallback takes the fork too)"
ka_fork_blank "x) S 1 (y" rcl_ka_parenfork "a fork named with ') ' inside ('x) S 1 (y', the third review's boot-6 example) carrying the keep-alive's cmdline, the keep-alive alive: the ppid parse keys off the LAST ') ' and leaves the fork alone, one cdmp_next and one loop (a parse keyed off the first ') ' reads the name's '1' as the ppid, kills the fork, and the stock loop starts a second cdmp_next)"
chk "the guard reads the kernel log with a plain dmesg in every scenario (second review S3: dmesg -c would clear the ring, -s cut it)" '! grep -qs "^dmesg " "$T"/*/trace'
echo "[32] static checks"
if cat "$CK" "$BOOT/checker_wrapper.sh" | grep -n '\$((' | grep -v '^[0-9]*:[[:space:]]*#' >/dev/null; then fail "arithmetic expansion in the checker"; else pass "no dollar-double-paren (the box's ash has no arithmetic expansion)"; fi
if cat "$CK" "$BOOT/checker_wrapper.sh" | sed 's/#.*//' | grep -nE '\[ "\$[A-Za-z_]+" = "\(" \]' >/dev/null; then fail "an unprefixed compare with ( (a parse error in that ash's test)"; else pass "no unprefixed compare with \"(\""; fi
if cat "$CK" "$BOOT/checker_wrapper.sh" | sed 's/#.*//' | grep -nE '(^|[;&[:space:]])(done|fi|esac|\})[[:space:]]*[0-9]*[<>]' >/dev/null; then fail "a redirection on a compound command (POSIX lets its failure end the shell)"; else pass "no redirection on a compound command (done/fi/esac/}): only on simple commands and subshells"; fi
builtins="if then else elif fi while do done for in case esac return exit break continue true false read echo test local export unset shift set eval exec cd wait trap"
funcs="say reap timer file_size any_disk is_loaded arm_elf valid_player usb_storage_attached load_ko alsa_nodes stock_parity_init driver_majors_ok try_mount unpeek ro_mark examine peek_once peek_stick save_fallback_log run_stock_forever stock_keepalive pick_player give_up watchdog rotate_plog cdmp_next start_netd_now takeover_from_stock updating fb00_window update_window no_takeover_update"
bad=""
for w in $(cat "$CK" "$BOOT/checker_wrapper.sh" | sed 's/#.*//' | sed 's/`/\n/g; s/&&/\n/g; s/||/\n/g; s/[;|]/\n/g' | awk '{ for(i=1;i<=NF;i++){ t=$i; if(t=="if"||t=="then"||t=="else"||t=="elif"||t=="while"||t=="do"||t=="!"||t=="{"||t=="}"||t=="("||t==")") continue; if(t ~ /^[A-Za-z_][A-Za-z_0-9]*=/) continue; if(t ~ /^[a-z_]+$/) print t; break } }' | sort -u); do
  case " $builtins $funcs " in *" $w "*) continue;; esac
  [ -e "$B/$w" ] || bad="$bad $w"
done
[ -z "$bad" ] && pass "every command word is a stock applet, an ash builtin or a function of the script" || fail "not on the box:$bad"
if cat "$T"/*/err 2>/dev/null | grep -v "broken.sh" | grep -qiE "not found|syntax error|Illegal|bad number|unexpected|closing paren"; then fail "a shell error in some scenario:"; cat "$T"/*/err | grep -v "broken.sh" | grep -iE "not found|syntax error|Illegal|bad number|unexpected|closing paren" | sort | uniq -c | head
else pass "no shell errors in any scenario's stderr"; fi

if [ $fails = 0 ]; then rm -rf "$T"; else echo "  its files stay in $T"; fi
echo "$([ $fails = 0 ] && echo PASSED || echo FAILED): $npass ok, $fails failure(s)"; exit $fails
