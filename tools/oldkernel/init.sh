#!/bin/sh
# init.sh — /init of the emulated machine: the player's tests on an old ARM kernel with one processor, its clock as slow as the unit's.
# Every program prints "=== RESULT name PASS|FAIL"; what a failing one said stands above it.
# The shell is the unit's own BusyBox, with no arithmetic and few commands (no cut, no tail): the times are printed as they are.
PATH=/bin:/sbin; export PATH
mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev 2>/dev/null
mount -t tmpfs tmpfs /tmp
ifconfig lo 127.0.0.1 up
echo "=== KERNEL `cat /proc/version`"
grep -E 'Processor|BogoMIPS' /proc/cpuinfo
/t/slowclock || echo "=== RESULT slowclock FAIL"

seconds(){ read now rest < /proc/uptime; echo ${now%.*}; }

run(){   # run NAME LINE PROGRAM...: a folder of its own, its output kept, passed when it ends with 0 and LINE stands in what it said
  name=$1; line=$2; shift 2
  mkdir -p "/tmp/$name"
  rm -rf /tmp/stick; cp -a /t/stick /tmp/stick
  from=`seconds`
  "$@" > /tmp/out 2> /tmp/err; code=$?
  when="from second $from to `seconds`"
  if [ $code = 0 ] && grep "$line" /tmp/out > /dev/null; then echo "=== RESULT $name PASS ($when)"
  else grep -v '^  ok ' /tmp/out; cat /tmp/err; echo; echo "=== RESULT $name FAIL (ended with $code, $when)"; fi      # (its last line may have no end)
  rm -rf "/tmp/$name" /tmp/out /tmp/err
}
cd /t
. /t/run.sh
echo "=== KERNEL SAYS:"
dmesg | grep -iE 'oops|bug|panic|undefined|unaligned|segfault|killed|scheduling|rt throttling'
echo "=== DONE"
sync
reboot -f
