#!/bin/sh
# vm-exclusive — the gate VM's one exclusive lock: a gate run and the CDJ emulator never at once (DECISIONS Q164, Q165;
# tools/gatevm/README.md). install.sh installs it as /usr/local/bin/vm-exclusive; test_gatevm.py tests a copy.
#   vm-exclusive gate|cdj COMMAND [ARGS...]   run COMMAND holding the lock as that side (gate: a gate run; cdj: the
#                                             emulator, its build and its decks)
#   vm-exclusive --holds gate|cdj             exit 0 when the caller already holds the lock as that side, else 1: its
#                                             descriptor 9 is the lock file, flock on it succeeds, and VM_EXCLUSIVE_HELD
#                                             names that side (the variable alone is not enough). For cdj also when a
#                                             process the caller descends from holds it as cdj (the check's
#                                             --ancestor-holds): one of the emulator's entry scripts started by another
#                                             through a program that closes descriptor 9, as its Python launcher does.
#                                             The lock then stays that ancestor's and lasts as long as it does
# The lock is flock(1) on /var/lib/mdj-vm/lock, taken on descriptor 9. COMMAND replaces this script (exec) with the
# descriptor and VM_EXCLUSIVE_HELD=side, so it holds the lock, and so does every child it starts: the kernel releases
# it when the last of them has ended (a crash, a kill or a reboot included). Before COMMAND runs, the other side's
# processes are looked for too, a run started without the lock (the copy of tools/vm_quiet_check.py that install.sh puts
# in /usr/local/lib/mdj-vm, --processes). /var/lib/mdj-vm/who names the last side to take the lock; it is never
# cleared, so while the lock is held it names the holder (verify.sh writes it too when it takes the lock itself).
# Exit: COMMAND's own; 64 usage; 69 not installed, or the check could not run; 75 busy (the lock is held, or the other
# side runs). No special built-in carries a redirection (in dash a failed one would end the script).
set -u
D=/var/lib/mdj-vm LIBDIR=/usr/local/lib/mdj-vm
LOCK=$D/lock WHO=$D/who CHK=$LIBDIR/vm_quiet_check.py
usage(){ echo "usage: vm-exclusive gate|cdj COMMAND [ARGS...]   or   vm-exclusive --holds gate|cdj" >&2; exit 64; }
missing(){ echo "vm-exclusive: $1 is missing or unreadable: the lock is not installed (sudo sh tools/gatevm/install.sh)" >&2; exit 69; }
if [ "${1:-}" = --holds ]; then
  [ $# = 2 ] || usage
  case $2 in gate|cdj) ;; *) usage ;; esac
  [ -e "$LOCK" ] || missing "$LOCK"
  [ "${VM_EXCLUSIVE_HELD:-}" = "$2" ] && [ /proc/self/fd/9 -ef "$LOCK" ] && flock -n 9 && exit 0
  [ "$2" = cdj ] && python3 -I "$CHK" --ancestor-holds cdj 2>/dev/null && exit 0
  exit 1
fi
[ $# -ge 2 ] || usage
case $1 in gate) other=emulator ;; cdj) other=gate ;; *) usage ;; esac
side=$1; shift
run(){
  flock -n 9 || { echo "vm-exclusive: refused ($side): the VM is busy; last taken by: $(cat "$WHO" 2>/dev/null)" >&2; exit 75; }
  python3 -I "$CHK" --processes "$other"; rc=$?
  [ $rc = 75 ] && { echo "vm-exclusive: refused ($side): the $other side runs without the lock (above)" >&2; exit 75; }
  [ $rc = 0 ] || { echo "vm-exclusive: $CHK failed (exit $rc): is the lock installed? (sudo sh tools/gatevm/install.sh)" >&2; exit 69; }
  printf '%s: %s (pid %s, since %s)\n' "$side" "$*" "$$" "$(date -u +%FT%TZ)" 2>/dev/null > "$WHO"
  VM_EXCLUSIVE_HELD=$side; export VM_EXCLUSIVE_HELD
  exec "$@"
}
run "$@" 9<"$LOCK"
missing "$LOCK"
