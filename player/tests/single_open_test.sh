#!/usr/bin/env bash
# single_open_test.sh — the player's device path against the control driver's single-open rule (FINDINGS Addendum 42,
# reviewer finding B1). Every cdmp_drv device refuses a second open with EBUSY; the player used to open /dev/keyb twice
# (O_WRONLY for LEDs/ioctls, then O_RDONLY for input), so on the unit it exited 43 on every boot. single_open_shim.c
# gives two stand-in files exactly that rule, across processes, and logs every open; the player runs its real device
# path on them (no framebuffer or audio on a PC, so it ends in exit 43 — for THOSE reasons only).
# Every run here passes --tty0 a file (or, in [4], a pty) the test owns, never the host's /dev/tty0: the console's
# blank-timer disarm (ESC[?25l ESC[9]) is written only where fb0 opens (mdj_player.c, mdj_console_disarm), and fb0
# never opens here, so no escape may reach --tty0 and the player must print no "console:" line (input-2).
#   usage: single_open_test.sh HOST_MDJ_PLAYER      (exit code = failures)
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; P="${1:?host mdj_player binary}"
T=$(mktemp -d); fails=0
ok(){ echo "  ok   $*"; }; bad(){ echo "  FAIL $*"; fails=$((fails+1)); }
gcc -O2 -Wall -Wextra -shared -fPIC -o "$T/so.so" "$HERE/single_open_shim.c" -ldl || { echo "cannot build the shim"; exit 1; }
: > "$T/keyb"; : > "$T/vfd"; : > "$T/tty0"; mkdir -p "$T/stick" "$T/sys"   # $T/tty0: --tty0 for the runs below, so none can touch the host's /dev/tty0 (input-2)
run() {   # run LOG OUT: the device path on the stand-ins; the host's own disks are never looked at (MDJ_SYSBLOCK)
  LD_PRELOAD="$T/so.so" MDJ_SINGLE_OPEN="$T/keyb:$T/vfd" MDJ_SHIM_LOG="$1" MDJ_SYSBLOCK="$T/sys" MDJ_NODEDIR="$T/nodes" \
    timeout 20 "$P" --stick "$T/stick" --keyb "$T/keyb" --vfd "$T/vfd" --fb "$T/nofb" --tty0 "$T/tty0" --pcm "$T/nopcm" > "$2" 2>&1
}

echo "[1] the shim behaves like the driver"
LD_PRELOAD="$T/so.so" MDJ_SINGLE_OPEN="$T/keyb" MDJ_SHIM_LOG="$T/neg.log" python3 -I -c "
import os, sys
a = os.open('$T/keyb', os.O_RDWR)
try: os.open('$T/keyb', os.O_RDONLY); sys.exit(1)
except OSError as e: sys.exit(0 if e.errno == 16 else 2)" && ok "a second open of a listed path gets EBUSY (16)" || bad "the shim does not refuse a second open"

echo "[1b] the shim refuses a NAND or memory device however it is reached (the second review of Addendum 45)"
cat > "$T/forb.c" <<'C'
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
int main(int c, char **v) {   /* v[1]: a scratch directory; every open below must fail */
  int got = 0, d; char p[512];
  got += open("/dev/mem", O_RDONLY) >= 0;
  got += open("//dev/./mem", O_RDONLY) >= 0;
  got += open("/dev/../dev/kmem", O_RDONLY) >= 0;
  if (chdir("/tmp") == 0) got += open("../dev/mem", O_RDONLY) >= 0;
  d = open("/dev", O_RDONLY | O_DIRECTORY); if (d >= 0) got += openat(d, "mem", O_RDONLY) >= 0;
  got += fopen("/dev/mem", "rb") != NULL;
  got += fopen("/dev/./mtd9", "r+b") != NULL;
  got += creat("/dev/mtd9", 0600) >= 0;
  snprintf(p, sizeof p, "%s/link", v[1]); if (symlink("/dev/mem", p) == 0) { got += open(p, O_RDONLY) >= 0; got += fopen(p, "rb") != NULL; }
  got += open("/proc/sys/vm/drop_caches", O_WRONLY) >= 0;          /* writes into /proc and /sys */
  got += fopen("/sys/class/leds/../leds/x/brightness", "w") != NULL;
  got += fopen("/sys/uid/otp/id", "w") != NULL;                    /* the stock kernel's fuse interface (Addendum 48) */
  got += open("/sys/module/unique_id/parameters/unlock", O_WRONLY) >= 0;
  int r = open("/proc/self/status", O_RDONLY); if (r < 0) got += 100; else close(r);   /* a read there is fine */
  printf("%d opened\n", got); return got != 0;
}
C
if gcc -O1 -o "$T/forb" "$T/forb.c" 2>/dev/null; then
  LD_PRELOAD="$T/so.so" MDJ_SHIM_LOG="$T/forb.log" "$T/forb" "$T" > "$T/forb.out" 2>&1; rc=$?
  n=$(grep -c FORBIDDEN "$T/forb.log" 2>/dev/null)
  [ $rc = 0 ] && [ "$n" = 14 ] && ok "10 ways to reach /dev/mem, /dev/kmem or /dev/mtd* (//, /./, .., relative, openat, fopen, creat, a symlink) and 4 writes into /proc and /sys (2 of them the kernel's fuse interface) are refused and logged; a read of /proc is not" || bad "the shim let one through: $(cat "$T/forb.out"), $n FORBIDDEN lines"
else bad "cannot build the shim's negative test"; fi

echo "[2] the player opens /dev/keyb and /dev/vfd once each"
run "$T/shim1.log" "$T/run1.out"; rc=$?
[ $rc = 43 ] && ok "exit 43 (no framebuffer, no audio on this PC)" || bad "exit $rc, want 43"
grep -q 'exit 43: cannot drive this hardware: no framebuffer no audio device$' "$T/run1.out" && ok "the reason names only the framebuffer and audio — the control/input device opened" || { bad "reason: $(grep 'exit 43' "$T/run1.out")"; }
n=$(grep -c "^open $T/keyb " "$T/shim1.log"); [ "$n" = 1 ] && ok "/dev/keyb opened exactly once" || bad "/dev/keyb opened $n times"
n=$(grep -c "^open $T/vfd " "$T/shim1.log"); [ "$n" = 1 ] && ok "/dev/vfd opened exactly once" || bad "/dev/vfd opened $n times"
grep -q "flags=0x[0-9a-f]*2 -> fd" <(grep "^open $T/keyb " "$T/shim1.log") && ok "keyb opened read-write (as the stock app: reads, LED writes and ioctls on one descriptor)" || bad "keyb not opened O_RDWR: $(grep "^open $T/keyb" "$T/shim1.log")"
! grep -q "EBUSY\|FORBIDDEN" "$T/shim1.log" && ok "no EBUSY, no NAND/memory device (/dev/mtd*, /dev/ubi*, /dev/mem) ever opened, nothing opened for writing under /proc or /sys" || bad "$(grep "EBUSY\|FORBIDDEN" "$T/shim1.log")"
! grep -q "^console:" "$T/run1.out" && ok "fb0 did not open, so the console blank timer is NOT disarmed: no 'console:' line, nothing written toward --tty0 (input-2)" || bad "the player entered the console-disarm path though fb0 did not open: $(grep '^console:' "$T/run1.out")"
[ ! -s "$T/tty0" ] && ok "--tty0 (a file the test owns, never the host's /dev/tty0) stays empty" || bad "--tty0 was written to: $(cat "$T/tty0")"

echo "[3] /dev/keyb already held (the stock app, or a second player): exit 43 that says why"
python3 -I -c "
import fcntl, os, subprocess, sys, time
fd = os.open('$T/keyb.lock', os.O_RDWR | os.O_CREAT); fcntl.flock(fd, fcntl.LOCK_EX)
r = subprocess.run(['bash', '-c', 'LD_PRELOAD=$T/so.so MDJ_SINGLE_OPEN=$T/keyb:$T/vfd MDJ_SHIM_LOG=$T/shim2.log MDJ_SYSBLOCK=$T/sys MDJ_NODEDIR=$T/nodes timeout 20 $P --stick $T/stick --keyb $T/keyb --vfd $T/vfd --fb $T/nofb --tty0 $T/tty0 --pcm $T/nopcm > $T/run2.out 2>&1; echo \$? > $T/rc2'])
"
rc=$(cat "$T/rc2" 2>/dev/null); [ "$rc" = 43 ] && ok "exit 43" || bad "exit $rc, want 43"
grep -q "Device or resource busy (another program has it open" "$T/run2.out" && ok "the log names EBUSY and the likely holder" || bad "$(grep -i keyb "$T/run2.out" | head -3)"
grep -q "no control/input device ($T/keyb: Device or resource busy)" "$T/run2.out" && ok "the exit-43 reason carries it too" || bad "$(grep 'exit 43' "$T/run2.out")"
! grep -q "^console:" "$T/run2.out" && ok "the EBUSY path did not disarm the console either (fb0 did not open)" || bad "$(grep '^console:' "$T/run2.out")"

echo "[4] the console escapes reach --tty0 ONLY when fb0 opens: a pty the test owns stays empty when it does not (input-2)"
# A pty, unlike a regular file, answers isatty(), so mdj_console_disarm would write ESC[?25l ESC[9] to it. fb0 does not
# open here (--fb a missing path), so the player must not enter the disarm path and the pty master must read zero bytes.
# With the fb0 guard dropped (if(fb_open&&!a->simu.sim) -> if(!a->simu.sim)) the player writes the escapes here and this fails.
python3 -I -c "
import os, subprocess, sys
mfd, sfd = os.openpty(); slave = os.ttyname(sfd)
env = dict(os.environ, LD_PRELOAD='$T/so.so', MDJ_SINGLE_OPEN='$T/keyb:$T/vfd', MDJ_SHIM_LOG='$T/shim4.log', MDJ_SYSBLOCK='$T/sys', MDJ_NODEDIR='$T/nodes')
with open('$T/run4.out', 'wb') as o:
    subprocess.run(['$P', '--stick', '$T/stick', '--keyb', '$T/keyb', '--vfd', '$T/vfd', '--fb', '$T/nofb', '--tty0', slave, '--pcm', '$T/nopcm'],
                   env=env, stdout=o, stderr=subprocess.STDOUT, timeout=20)
os.set_blocking(mfd, False)
data = b''
try:
    while True:
        chunk = os.read(mfd, 4096)
        if not chunk: break
        data += chunk
except BlockingIOError:
    pass
sys.exit(1 if data else 0)
" && ok "no byte reaches the pty --tty0 when fb0 does not open (the 'escapes only when fb0 opened' rule is pinned)" || bad "bytes were written toward --tty0 though fb0 did not open: $(sed -n 's/\x1b/ESC/g;p' "$T/run4.out" 2>/dev/null | grep -i console | head -1)"
! grep -q "^console:" "$T/run4.out" && ok "and no 'console:' line (the disarm path was not entered)" || bad "$(grep '^console:' "$T/run4.out")"

if [ $fails = 0 ]; then rm -rf "$T"; else echo "  its files stay in $T"; fi
echo "$([ $fails = 0 ] && echo 'SINGLE-OPEN TEST PASSED' || echo 'SINGLE-OPEN TEST FAILED'): $fails failure(s)"; exit $fails
