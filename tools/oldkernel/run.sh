#!/usr/bin/env bash
# run.sh KERNEL INITRAMFS LOG — boot the old kernel on one emulated ARM926 (the unit's processor), run every test, and judge what
# it said (judge.py). 0: all passed. KERNEL is vmlinuz-2.6.32-5-versatile out of Debian squeeze's package
# linux-image-2.6.32-5-versatile (README.md says where it comes from).
set -uo pipefail
timeout 3600 qemu-system-arm -M versatilepb -cpu arm926 -m 128 -kernel "$1" -initrd "$2" \
  -append "console=ttyAMA0 user_debug=31 panic=1" -nographic -no-reboot -monitor none -serial stdio < /dev/null > "$3" 2>&1
python3 -I -B "$(dirname "$0")/judge.py" "$3"
