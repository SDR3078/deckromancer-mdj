#!/bin/bash
# setup.sh — the toolchain verify.sh needs, on Ubuntu 24.04 (run as root). Pinned where the result depends on it:
#   zig 0.17.0 (clang/lld 22.1.8): the ARM cross-compiler; the released images' binaries came from exactly this version,
#     and the cross-build is deterministic, so a different version changes every image hash.
#   zopfli 0.4.3: the initramfs compressor; another version can compress differently and change the image hashes.
#   Spleen 2.1.0: the bitmap fonts src/mdj_fonts.h was generated from (only for the regeneration check).
# Also: gcc with ASan/UBSan/TSan, dash, qemu-user (the box's BusyBox, kobs-ng and our ARM builds run under it), ffmpeg
# (optional: the real-file legs), and binfmt_misc for qemu-arm with the F flag (the logger test runs the stock rootfs
# in a chroot). The other Python modules are pinned to the versions of the release runs #10 to #12 (Addendum 56), and
# git and unzip are what HANDOVER.md §5 lays the inputs out with. psmisc gives the host its killall, which the boot emulator's
# dash run needs (Addendum 58: a machine without it fails those legs for that reason alone).
set -e
apt-get update -qq || true
apt-get install -y gcc dash file bc curl qemu-user-static ffmpeg python3 python3-pip git unzip psmisc
pip install --break-system-packages ziglang==0.17.0 zopfli==0.4.3 pycryptodome==3.24.0 pillow==12.3.0 lief==1.0.0 pyrekordbox==0.4.4
python3 -m ziglang version | grep -qx 0.17.0
# binfmt_misc: qemu-arm with the F (fix-binary) flag, so ARM binaries also run inside a chroot
if [ -d /proc/sys/fs/binfmt_misc ]; then
  mountpoint -q /proc/sys/fs/binfmt_misc || mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc
  [ -e /proc/sys/fs/binfmt_misc/qemu-arm ] || grep -v '^#' /usr/lib/binfmt.d/qemu-arm.conf > /proc/sys/fs/binfmt_misc/register
  grep -q '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm || echo "warning: qemu-arm binfmt lacks the F flag: the logger test (verify.sh §4) cannot run, so a release run fails"
fi
# Spleen 2.1.0 (BSD-2), for gen/mkfonts.py's regeneration check
C="$HOME/.cache/mdj"; mkdir -p "$C"
if [ ! -d "$C/spleen-2.1.0" ]; then
  curl -sSfL -o "$C/spleen-2.1.0.tar.gz" https://github.com/fcambus/spleen/releases/download/2.1.0/spleen-2.1.0.tar.gz
  echo "8b47c56f1a6eb858fbcf9e34530557404b02fbb3455e38e64fb84473fd0c372f  $C/spleen-2.1.0.tar.gz" | sha256sum -c -
  tar -C "$C" -xzf "$C/spleen-2.1.0.tar.gz"
fi
echo "toolchain ready: zig $(python3 -m ziglang version), $(qemu-arm-static --version | head -1)"
