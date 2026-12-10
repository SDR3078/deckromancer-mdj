#!/usr/bin/env bash
# setup-re.sh — rebuild the firmware reverse-engineering toolchain (Ubuntu 24.04, Python 3.12)
# Tested in the Claude sandbox on 2026-10-07. Everything here is reproducible/offline-safe except the downloads.
set -euo pipefail
export DEBIAN_FRONTEND=noninteractive

echo "[1/5] apt: disassemblers, extractors, u-boot/dtc tools"
apt-get update -qq >/dev/null 2>&1 || true
apt-get install -y -qq --no-install-recommends \
  radare2 binutils-multiarch binutils-arm-none-eabi binutils-mips-linux-gnu \
  p7zip-full squashfs-tools lzop zstd lz4 cpio mtd-utils device-tree-compiler u-boot-tools \
  bsdextrautils xxd unzip unar lziprecover erofs-utils android-sdk-libsparse-utils \
  openjdk-21-jdk-headless >/dev/null

echo "[2/5] pip: unblob, capstone, lief, pyelftools"
pip install --break-system-packages -q unblob capstone lief pyelftools

echo "[3/5] binwalk 2.3.4 from GitHub source (the PyPI 'binwalk' package is an empty stub)"
cd /tmp
curl -sL -o binwalk-2.3.4.tar.gz https://codeload.github.com/ReFirmLabs/binwalk/tar.gz/refs/tags/v2.3.4
tar xzf binwalk-2.3.4.tar.gz
pip install --break-system-packages -q ./binwalk-2.3.4
# Python 3.12 removed the 'imp' module that binwalk 2.3.4 still imports -> tiny shim
BW=$(python3 -c "import binwalk,os;print(os.path.dirname(binwalk.__file__))")/core
cat > "$BW/imp.py" <<'EOF'
import importlib.util, sys
def load_source(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[name] = mod
    spec.loader.exec_module(mod)
    return mod
EOF
sed -i 's/^\(\s*\)import imp$/\1from binwalk.core import imp/' "$BW/module.py" "$BW/plugin.py"
binwalk --help >/dev/null && echo "    binwalk OK"

echo "[4/5] Ghidra 12.1.4 (headless decompiler) -> /opt"
if [ ! -d /opt/ghidra_12.1.4_PUBLIC ]; then
  curl -sL -o /tmp/ghidra.zip \
    "https://github.com/NationalSecurityAgency/ghidra/releases/download/Ghidra_12.1.4_build/ghidra_12.1.4_PUBLIC_20260921.zip"
  unzip -q /tmp/ghidra.zip -d /opt && rm /tmp/ghidra.zip
fi
ls /opt/ghidra_12.1.4_PUBLIC/support/analyzeHeadless >/dev/null && echo "    ghidra OK"

echo "[5/5] sanity"
r2 -v | head -1
unblob --version
java -version 2>&1 | head -1
echo "done."

# --- ARMv5 (i.MX23 / ARM926EJ-S) cross-toolchain for on-device helpers ---
# Modern glibc is unusable (static needs kernel>=3.2; dynamic needs GLIBC_2.34; device is
# 2.6.31 / glibc 2.5). musl via Zig solves both: tiny static ARMv5 binaries, low kernel floor.
pip install --break-system-packages -q ziglang            # bundles musl + compiler-rt
apt-get install -y -qq --no-install-recommends qemu-user-static \
    gcc-arm-linux-gnueabi binutils-arm-linux-gnueabi        # qemu to test, binutils for readelf -A
# build: static ARM926EJ-S binary that runs on the MDJ kernel:
#   python3 -m ziglang cc -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static -o OUT src.c atomics.c
#   qemu-arm-static ./OUT ...          # dev/test on x86 before hardware
