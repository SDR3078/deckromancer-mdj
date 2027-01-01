#!/bin/bash
# setup.sh — the toolchain verify.sh needs, on Ubuntu 24.04 (run as root). Pinned where the result depends on it:
#   zig 0.17.0 (clang/lld 22.1.8): the ARM cross-compiler; the released images' binaries came from exactly this version,
#     and the cross-build is deterministic, so a different version changes every image hash.
#   zopfli 0.4.3: the initramfs compressor; another version can compress differently and change the image hashes.
#   Spleen 2.1.0: the bitmap fonts src/common/mdj_fonts.h was generated from (only for the regeneration check).
#   clang-format 22.1.8: the layout of the player's C (tools/format.sh); another version breaks lines at other places.
# Also: gcc with ASan/UBSan/TSan, dash, qemu-user (the box's BusyBox, kobs-ng and our ARM builds run under it), ffmpeg
# (optional: the real-file legs), and binfmt_misc for qemu-arm with the F flag (the logger test runs the stock rootfs
# in a chroot). The other Python modules are pinned to the versions of the release runs #10 to #12 (Addendum 56), and
# git and unzip are what HANDOVER.md §5 lays the inputs out with. psmisc gives the host its killall, which the boot emulator's
# dash run needs (Addendum 58: a machine without it fails those legs for that reason alone).
set -e
apt-get update -qq || true
apt-get install -y gcc dash file bc curl qemu-user-static ffmpeg python3 python3-pip git unzip psmisc
MODULES="ziglang==0.17.0 zopfli==0.4.3 pycryptodome==3.24.0 pillow==12.3.0 lief==1.0.0 pyrekordbox==0.4.4"
# pip can stop where Ubuntu's own packages have brought an older copy of one of them, for it cannot take that away. The second
# call lets that one lie and puts ours into /usr/local, where Python looks first
pip install --break-system-packages $MODULES || pip install --break-system-packages --ignore-installed $MODULES
python3 -m ziglang version | grep -qx 0.17.0
# binfmt_misc: qemu-arm with the F (fix-binary) flag, so ARM binaries also run inside a chroot. A container may refuse the first
# two steps: the rest of the toolchain is set up all the same, and the warning says what cannot run
if [ -d /proc/sys/fs/binfmt_misc ]; then
  mountpoint -q /proc/sys/fs/binfmt_misc || mount -t binfmt_misc binfmt_misc /proc/sys/fs/binfmt_misc || true
  [ -e /proc/sys/fs/binfmt_misc/qemu-arm ] || grep -v '^#' /usr/lib/binfmt.d/qemu-arm.conf > /proc/sys/fs/binfmt_misc/register || true
  grep -qs '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm || echo "warning: qemu-arm binfmt lacks the F flag: the logger test (verify.sh §4) cannot run, so a release run fails"
fi
# Two downloads, and only some checks need them: where one is gone, or is another file than it was, a warning names it and
# nothing is unpacked. The first is Spleen 2.1.0 (BSD-2), for gen/mkfonts.py's regeneration check
C="$HOME/.cache/mdj"; mkdir -p "$C"
if [ ! -d "$C/spleen-2.1.0" ]; then
  if curl -sSfL -o "$C/spleen-2.1.0.tar.gz" https://github.com/fcambus/spleen/releases/download/2.1.0/spleen-2.1.0.tar.gz &&
      echo "8b47c56f1a6eb858fbcf9e34530557404b02fbb3455e38e64fb84473fd0c372f  $C/spleen-2.1.0.tar.gz" | sha256sum -c -; then
    tar -C "$C" -xzf "$C/spleen-2.1.0.tar.gz"
  else
    echo "warning: no Spleen 2.1.0 fonts, for the reason above: the check fonts.regenerate cannot run, so a release run fails"
  fi
fi
# The second is clang-format 22.1.8 (Apache-2.0), for tools/format.sh: one program out of the wheel that PyPI has of it, not into
# the system's Python
if [ ! -x "$C/clang-format-22.1.8/clang-format" ]; then
  if curl -sSfL -o "$C/clang-format-22.1.8.whl" https://files.pythonhosted.org/packages/e5/88/b82c066fa807da4ca2518fecf79071361f6324b77375e5e92c059c0697fd/clang_format-22.1.8-py2.py3-none-manylinux_2_27_x86_64.manylinux_2_28_x86_64.whl &&
      echo "b00cff6bfd1f1686f073a4fdf1cb937dbd58bf7510c659477805c03afdea0816  $C/clang-format-22.1.8.whl" | sha256sum -c -; then
    unzip -q -o -j "$C/clang-format-22.1.8.whl" clang_format/data/bin/clang-format '*/licenses/LICENSE.md' -d "$C/clang-format-22.1.8"
    chmod 755 "$C/clang-format-22.1.8/clang-format"
  else
    echo "warning: no clang-format 22.1.8, for the reason above: the checks source.format and format.self cannot run, so a release run fails"
  fi
fi
# ... and in the home of whoever called sudo, where his own checks look for it (check.sh, which needs no root)
if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then
  his="$(getent passwd "$SUDO_USER" | cut -d: -f6)/.cache"
  for tool in spleen-2.1.0 clang-format-22.1.8; do
    [ -d "$C/$tool" ] && [ ! -d "$his/mdj/$tool" ] || continue     # (what could not be fetched is not in $C)
    for folder in "$his" "$his/mdj"; do                            # (one that is there keeps its mode)
      [ -d "$folder" ] || install -d -m 700 -o "$SUDO_USER" "$folder"
    done
    cp -r "$C/$tool" "$his/mdj/"
    chown -R "$SUDO_USER" "$his/mdj/$tool"
  done
fi
echo "toolchain ready: zig $(python3 -m ziglang version), $(qemu-arm-static --version | head -1)"
