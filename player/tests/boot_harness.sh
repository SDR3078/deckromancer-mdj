#!/usr/bin/env bash
# boot_harness.sh — the boot emulator shared by checker_test.sh (fixed scenarios) and boot_soak.py (randomised boots),
# FINDINGS Addendum 42. Source it after setting HERE (this directory), CK (the checker) and T (a scratch dir).
# It builds the stand-in player (boot_mock.c), the box's command set in $B (the REAL BusyBox 1.15 applets under
# qemu-arm when CK_BUSYBOX_ROOT is set, else copies of host binaries) plus stubs for insmod/lsmod/mount/umount, and defines
# new_sim / add_stick / actions / run_ck / starts / stocked / dump.
BBROOT="${CK_BUSYBOX_ROOT:-}"
if [ -n "$BBROOT" ]; then QEMU=$(command -v qemu-arm-static)
  # qemu's -L prefix serves any path that exists under it — and the extracted rootfs has an EMPTY proc/, so pidof,
  # killall and ps under qemu saw no processes at all. The sysroot is therefore just the loader, the libraries and
  # busybox; every other path (/proc, /dev/null, the scenario files) is the host's.
  mkdir -p "$T/qroot/bin"; ln -sfn "$BBROOT/lib" "$T/qroot/lib"; ln -sfn "$BBROOT/bin/busybox" "$T/qroot/bin/busybox"
  BBROOT="$T/qroot"; CKSH="$QEMU -L $BBROOT $BBROOT/bin/busybox ash"
  echo "(the box's REAL BusyBox 1.15 ash + applets, via qemu-arm)"
else CKSH="$(command -v dash)"; echo "(dash + host applets; set CK_BUSYBOX_ROOT=<stock rootfs> for the box's real BusyBox)"; fi
gcc -O2 -std=gnu11 -o "$T/mock" "$HERE/boot_mock.c" || { echo "cannot build boot_mock"; exit 1; }

# ---- the box's command set: the stock applets (real busybox under qemu, or COPIES of the host's binaries) ----
# Copies, never links (the seventh review's boot-4): a stub a scenario or a cut writes with `> "$B/x"` must replace a file in
# $T, not write through a link into the host's /usr/bin (how the container's /usr/bin/mknod became a stub, more than once).
# checker_test.sh checks that $B holds no link.
B="$T/bin"; mkdir -p "$B"
for a in cat cp date dd df echo env grep kill killall ln ls md5sum mkdir mkfifo mknod mv nice pidof ps pwd renice rm rmdir sleep sync uptime which; do
  if [ -n "$BBROOT" ]; then printf '#!/bin/sh\nexec %s -L %s %s/bin/busybox %s "$@"\n' "$QEMU" "$BBROOT" "$BBROOT" "$a" > "$B/$a"; chmod 755 "$B/$a"
  else p=$(type -P "$a" 2>/dev/null) && cp -L "$p" "$B/$a"; fi; done
if [ -n "$BBROOT" ]; then for a in sh ash; do printf '#!/bin/sh\nexec %s -L %s %s/bin/busybox ash "$@"\n' "$QEMU" "$BBROOT" "$BBROOT" > "$B/$a"; chmod 755 "$B/$a"; done
else cp -L "$(command -v dash)" "$B/sh"; cp -L "$(command -v dash)" "$B/ash"; fi
# ---- stubs (host scripts; $SIM is the scenario directory) ----
cat > "$B/insmod" <<'EOF'
#!/bin/sh
PATH=/usr/sbin:/usr/bin:/sbin:/bin
# records the call in order; a missing file fails; modexample "switches the USB mux": the stick timeline starts
echo "insmod $*" >> "$SIM/trace"
[ -f "$1" ] || exit 1
m=$(basename "$1" .ko); echo "$m" >> "$SIM/loaded"
[ "$m" = modexample ] && [ -x "$SIM/hotplug.sh" ] && { "$SIM/hotplug.sh" > /dev/null 2>&1 & }
exit 0
EOF
cat > "$B/lsmod" <<'EOF'
#!/bin/sh
PATH=/usr/sbin:/usr/bin:/sbin:/bin
echo "Module                  Size  Used by"
[ -f "$SIM/loaded" ] && while read m; do echo "$m 12345 0"; done < "$SIM/loaded"
exit 0
EOF
cat > "$B/mount" <<'EOF'
#!/bin/sh
PATH=/usr/sbin:/usr/bin:/sbin:/bin
# mount -t TYPE -o OPTS NODE DIR. The volume behind NODE is $SIM/vol/<node name>/ (+ .fstype vfat|ntfs|exfat, and
# .noopts = rejects the stock option string); its files are copied into DIR; a rw mount is written back at umount.
# The kernel's one-superblock-per-device rule is modelled: a device already mounted elsewhere with a different
# read-only state refuses a second mount with EBUSY (2.6.31 fs/super.c get_sb_bdev; the checker's unpeek() and
# save_fallback_log rely on it -- Addendum 58's sixth review, boot-1; checker_test.sh [38s] drives it directly, the seventh's
# boot-2). $SIM/held.<dir>: "node mode dir".
t=""; o=""
while [ $# -gt 2 ]; do case "$1" in -t) t=$2; shift 2;; -o) o=$2; shift 2;; *) shift;; esac; done
node=$1; dir=$2; n=$(basename "$node"); v="$SIM/vol/$n"
echo "mount -t $t -o $o $n $dir" >> "$SIM/trace"
[ -b "$node" ] || exit 1
[ -d "$v" ] || exit 1
ft=$(cat "$v.fstype" 2>/dev/null || echo vfat); [ "$t" = "$ft" ] || exit 1
case "$o" in *shortname=winnt*) [ -e "$v.noopts" ] && exit 1;; esac
mode=ro; case ",$o," in *,rw,*) mode=rw;; esac
for hf in "$SIM"/held.*; do [ -f "$hf" ] || continue; read hn hm hd < "$hf"
  [ "$hn" = "$n" ] && [ "$hm" != "$mode" ] && { echo "mount: $n EBUSY ($hm on $hd, $mode asked for $dir)" >> "$SIM/trace"; exit 1; }
done
cp -a "$v"/. "$dir"/ 2>/dev/null
echo "$n $mode $dir" > "$SIM/held.$(echo "$dir" | md5sum | cut -c1-8)"
case ",$o," in *,rw,*) echo "$v" > "$SIM/rw.$(echo "$dir" | md5sum | cut -c1-8)";; esac
exit 0
EOF
cat > "$B/umount" <<'EOF'
#!/bin/sh
PATH=/usr/sbin:/usr/bin:/sbin:/bin
lazy=""; [ "$1" = "-l" ] && { lazy=" -l"; shift; }
dir=$1; echo "umount$lazy $dir" >> "$SIM/trace"
k="$SIM/rw.$(echo "$dir" | md5sum | cut -c1-8)"
if [ -f "$k" ]; then v=$(cat "$k"); cp -a "$dir"/. "$v"/ 2>/dev/null; rm -f "$k"; fi
rm -f "$SIM/held.$(echo "$dir" | md5sum | cut -c1-8)"
[ -d "$dir" ] && find "$dir" -mindepth 1 -delete 2>/dev/null
exit 0
EOF
chmod 755 "$B/insmod" "$B/lsmod" "$B/mount" "$B/umount"
FAKEDEV="$T/blockprobe"; mknod "$FAKEDEV" b 8 250 2>/dev/null || { echo "cannot mknod block devices here: the emulator needs them"; exit 1; }; rm -f "$FAKEDEV"

# ---- a scenario ----
new_sim() {   # new_sim NAME: an empty box
  SIM="$T/$1"; rm -rf "$SIM"; CK_SECS=""; CK_RC=""; CK_LIMIT=0      # dump() reports run_ck only after one ran here
  mkdir -p "$SIM/drv" "$SIM/sys/block" "$SIM/sys/usb" "$SIM/vol" "$SIM/dev" "$SIM/nodes" "$SIM/mnt0" "$SIM/peek" "$SIM/syssnd/pcmC1D0p" "$SIM/mock"
  : > "$SIM/trace"; : > "$SIM/loaded"; : > "$SIM/mock/actions"; : > "$SIM/mock/trace"; : > "$SIM/log"
  for k in smscusbnet smsc9500 modexample; do : > "$SIM/drv/$k.ko"; done
  echo "116:48" > "$SIM/syssnd/pcmC1D0p/dev"
  printf '  1 mem\n  4 tty\n 90 mtd\n116 alsa\n250 cdmp_drv\n251 cdmp_drv\n252 cdmp_drv\n253 cdmp_drv\n254 cdmp_drv\n' > "$SIM/devices"
  printf '#!/bin/sh\n' > "$SIM/hotplug.sh"; chmod 755 "$SIM/hotplug.sh"
  printf '#!/bin/sh\necho udevtrigger >> "$SIM/trace"\n' > "$SIM/udevtrigger"; chmod 755 "$SIM/udevtrigger"
  printf '#!/bin/sh\necho "stock start" >> "$SIM/trace"; sleep 2\n' > "$SIM/cdmp_next"; chmod 755 "$SIM/cdmp_next"
  printf '#!/bin/sh\necho "netd start $*" >> "$SIM/trace"\n' > "$SIM/netd"; chmod 755 "$SIM/netd"
  cp "$T/mock" "$SIM/player"
}
add_stick() {   # add_stick DISK FSTYPE USB_AT BLOCK_AT [part|whole]  -> $VOL = the volume directory to fill
  local disk=$1 fs=$2 usb_at=$3 blk_at=$4 layout=${5:-part} min dev
  case $disk in sda) min=0;; sdb) min=16;; sdc) min=32;; *) min=48;; esac
  dev=$disk; [ "$layout" = part ] && dev=${disk}1
  mkdir -p "$SIM/vol/$dev"; echo "$fs" > "$SIM/vol/$dev.fstype"; VOL="$SIM/vol/$dev"
  { echo "( sleep $usb_at; mkdir -p '$SIM/sys/usb/1-$min:1.0'; echo 08 > '$SIM/sys/usb/1-$min:1.0/bInterfaceClass' ) &"
    echo "( sleep $blk_at; mkdir -p '$SIM/sys/block/$disk'; echo '8:$min' > '$SIM/sys/block/$disk/dev'"
    [ "$layout" = part ] && echo "  mkdir -p '$SIM/sys/block/$disk/${disk}1'; echo '8:$((min+1))' > '$SIM/sys/block/$disk/${disk}1/dev'"
    echo ") &"; } >> "$SIM/hotplug.sh"
}
actions() { printf '%s\n' "$@" > "$SIM/mock/actions"; }
seen_stop() { cat "$SIM/trace" "$SIM/log" "$SIM/mock/trace" 2>/dev/null | grep -qE "$1"; }
run_ck() {   # run_ck STOP_REGEX MAX_SECS [VAR=value ...] — until STOP_REGEX shows in a trace/log or MAX_SECS. A checker that exits
            # ends the wait at once, unless it handed the boot to stock first (see below). Sets ALIVE (1: the checker was still
            # running at the end), CK_RC (its exit status, if it exited), CK_SECS, and CK_LIMIT (1: MAX_SECS ended the wait);
            # dump() prints them, and at a limit any process named cdmp_next (the checker's stock loop waits while one runs)
            # (CK_SCRIPT runs another script than the checker, CK_PATH another PATH, CK_NS a namespace launcher: the wrapper tests)
  local stop=$1 max=$2; shift 2; local i=0 t0 w; t0=$(date +%s.%N); CK_RC=""; CK_LIMIT=0; rm -f "$SIM/ps_at_limit"
  ( cd "$SIM" && exec setsid ${CK_NS:-} env SIM="$SIM" MOCK_DIR="$SIM/mock" MDJ_TEST_ONESHOT=1 \
      MDJ_PLAYER_BIN="$SIM/player" MDJ_STOCK_BIN="$SIM/cdmp_next" MDJ_LOG="$SIM/log" MDJ_PLOG="$SIM/plog" MDJ_OVERRIDE="$SIM/override" \
      MDJ_RAMPLAYER="$SIM/ramplayer" MDJ_NETD="$SIM/netd" MDJ_MNT="$SIM/mnt0" MDJ_PEEK="$SIM/peek" MDJ_NODEDIR="$SIM/nodes" \
      MDJ_SYSBLOCK="$SIM/sys/block" MDJ_SYSUSB="$SIM/sys/usb" MDJ_SYSSND="$SIM/syssnd" MDJ_PROCDEVICES="$SIM/devices" \
      MDJ_DEVDIR="$SIM/dev" MDJ_DRIVER="$SIM/drv/modexample.ko" MDJ_DRVDIR="$SIM/drv" MDJ_UDEVTRIGGER="$SIM/udevtrigger" \
      MDJ_HB="$SIM/hb" MDJ_HB_GRACE=2 MDJ_HB_PERIOD=1 MDJ_EARLY_SECS=3 MDJ_WIN_SECS=60 MDJ_STICK_WAIT_NONE=2 MDJ_STICK_WAIT_MAX=6 \
      MDJ_HANDOVER_FILE="$SIM/ho" MDJ_STICK_SETTLE=2 \
      MDJ_PINGOUT="$SIM/ping.out" MDJ_ELF_EM='>' "$@" PATH="${CK_PATH:-$B}" $CKSH "${CK_SCRIPT:-$CK}" > "$SIM/out" 2> "$SIM/err" ) &
  local pid=$!; ALIVE=1
  while :; do
    if ! kill -0 $pid 2>/dev/null; then
      ALIVE=0; wait $pid 2>/dev/null; CK_RC=$?
      # The checker has ended. In these tests it does so, with status 0, right after it hands the boot to stock: having
      # started the stock app (MDJ_TEST_ONESHOT) or, in add-on observe mode, the LAN daemon. Killing the group at once can
      # take the stand-in it has just started with it, before that logs itself: release run #8 of Addendum 54 most likely
      # failed [9] so ("stock start"), and [34]/[35]'s "netd start" can go the same way. After THAT exit, keep looking for
      # STOP_REGEX until MAX_SECS, then give the group the 0.5 s the running path gives it (boot_soak.py gives this case
      # 0.5 s too). Any other end (another status, no hand-over in the log) stops at once, as before: a line a child
      # writes late must never stand in for a checker that died.
      if [ "$CK_RC" = 0 ] && grep -qE "running STOCK cdmp_next|add-on: stock keeps the boot" "$SIM/log" 2>/dev/null; then
        while [ -n "$stop" ] && ! seen_stop "$stop"; do
          [ $i -ge $((max*5)) ] && { CK_LIMIT=1; break; }; sleep 0.2; i=$((i+1)); done
        sleep 0.5
      fi
      break
    fi
    if [ -n "$stop" ] && seen_stop "$stop"; then sleep 0.5; kill -0 $pid 2>/dev/null || ALIVE=0; break; fi
    sleep 0.2; i=$((i+1)); [ $i -ge $((max*5)) ] && { CK_LIMIT=1; break; }
  done
  CK_SECS=$(echo "$(date +%s.%N) - $t0" | bc)
  [ $CK_LIMIT = 1 ] && ps -eo pid=,ppid=,stat=,etimes=,comm=,args= 2>/dev/null | awk '$5 == "cdmp_next"' > "$SIM/ps_at_limit"
  # in a PID namespace the script is its init, which ignores SIGTERM: kill it outright (its namespace dies with it)
  if [ -n "${CK_NS:-}" ]; then kill -KILL -- -$pid 2>/dev/null; else kill -TERM -- -$pid 2>/dev/null; sleep 0.2; kill -KILL -- -$pid 2>/dev/null; fi
  wait $pid 2>/dev/null; w=$?
  [ "$ALIVE" = 0 ] && [ -z "$CK_RC" ] && CK_RC=$w     # it ended by itself in the last 0.5 s
  return 0
}
starts() { grep -c "^start " "$SIM/mock/trace"; }          # player starts (any candidate)
stocked() { grep -q "stock start" "$SIM/trace"; }
dump() { [ -n "${CK_SECS:-}" ] && echo "    --- run_ck: $CK_SECS s; the checker $([ "${ALIVE:-1}" = 1 ] && echo "was still running" || echo "had exited, status ${CK_RC:-?}")$([ "${CK_LIMIT:-0}" = 1 ] && echo "; stopped by the time limit")"
  [ -s "$SIM/ps_at_limit" ] && { echo "    --- processes named cdmp_next at the limit"; sed 's/^/    /' "$SIM/ps_at_limit"; }
  echo "    --- trace"; sed 's/^/    /' "$SIM/trace" | tail -25; echo "    --- mock"; sed 's/^/    /' "$SIM/mock/trace" | tail -12; echo "    --- log"; sed 's/^/    /' "$SIM/log" | tail -15; echo "    --- err"; sed 's/^/    /' "$SIM/err" | tail -5; }
chk() { if eval "$2"; then pass "$1"; else fail "$1"; dump; fi; }

