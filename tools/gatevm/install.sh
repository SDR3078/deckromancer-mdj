#!/bin/sh
# install.sh — set up the gate VM's exclusive lock (DECISIONS Q165; README.md here). Run it on the gate VM, once and again
# after vm-exclusive.sh or tools/vm_quiet_check.py change (verify.sh then requires the installed check to equal the
# tree's):   sudo sh tools/gatevm/install.sh
# It refuses while the lock is held (a gate run or the emulator going), then runs the tests (tools/vm_quiet_check.py
# --selftest and test_gatevm.py here): a failure installs nothing. Then:
#   /var/lib/mdj-vm                          root:root 0755: nobody else can replace what is in it
#   /var/lib/mdj-vm/lock, who                root:root 0666 regular files: both sides, root's gate runs and the user's
#                                            emulator, open them. An earlier install (the folder and the files the
#                                            user's, 2026-11-26) is moved to this state: the lock file kept as it is
#                                            (anyone holding it keeps holding), any of the two that is not a regular file
#                                            (a link) replaced
#   /usr/local/lib/mdj-vm/vm_quiet_check.py  root:root 0644, this tree's copy (vm-exclusive runs it)
#   /usr/local/bin/vm-exclusive              root:root 0755, vm-exclusive.sh
# Owners are given as numbers (0:0): no group is assumed. Touches nothing else.
# Exit: 0 installed; 1 not root, or the tests failed; 75 the lock is held.
set -eu
[ "$(id -u)" = 0 ] || { echo "install.sh: run it with sudo" >&2; exit 1; }
here=$(cd "$(dirname "$0")" && pwd); tree=$(cd "$here/../.." && pwd)
D=/var/lib/mdj-vm
if [ -f "$D/lock" ] && ! flock -n "$D/lock" true; then
  echo "install.sh: the lock is held (last taken by: $(cat "$D/who" 2>/dev/null)): install once it is free" >&2; exit 75
fi
python3 -I "$tree/tools/vm_quiet_check.py" --selftest && python3 -I "$here/test_gatevm.py" ||
  { echo "install.sh: the tests failed: nothing installed" >&2; exit 1; }
mkdir -p "$D"; chown 0:0 "$D"; chmod 0755 "$D"
for f in "$D/lock" "$D/who"; do
  if [ -L "$f" ] || [ ! -f "$f" ]; then rm -f "$f"; touch "$f"; fi
  chown 0:0 "$f"; chmod 0666 "$f"
done
install -d -o 0 -g 0 -m 0755 /usr/local/lib/mdj-vm
install -o 0 -g 0 -m 0644 "$tree/tools/vm_quiet_check.py" /usr/local/lib/mdj-vm/vm_quiet_check.py
install -o 0 -g 0 -m 0755 "$here/vm-exclusive.sh" /usr/local/bin/vm-exclusive
echo "installed: /usr/local/bin/vm-exclusive, /usr/local/lib/mdj-vm/vm_quiet_check.py, $D/lock and $D/who (root, 0666)"
