#!/usr/bin/env bash
# kobs_imgverify.sh — ask the unit's OWN updater whether it accepts an image: /usr/bin/kobs-ng from the stock rootfs,
# run under qemu-arm as `kobs-ng imgverify -v IMAGE` (the bootstream_verify the stock flasher runs before it writes:
# header SHA-1, the zero-key DEK, every command checksum, the file SHA-1 trailer; it does not check LOAD CRCs, which
# sbv2_pack.py --check and imgverify/ do). One change to that binary: its "/proc/cpuinfo" path string points at a file
# saying "Hardware : Freescale MX23" (qemu fakes cpuinfo; kobs-ng refuses to run on anything else). Nothing else.
#   usage: kobs_imgverify.sh STOCK_ROOT IMAGE.gci [IMAGE.gci ...]      (STOCK_ROOT: from extract_rootfs.sh)
set -u
ROOT="$(readlink -f "${1:?stock rootfs}")"; shift
[ $# -ge 1 ] || { echo "kobs_imgverify: no image given"; exit 2; }
[ -x "$ROOT/usr/bin/kobs-ng" ] || { echo "kobs_imgverify: no usr/bin/kobs-ng under $ROOT"; exit 2; }
command -v qemu-arm-static >/dev/null || { echo "kobs_imgverify: qemu-arm-static missing"; exit 2; }
IMGS=(); for img in "$@"; do [ -f "$img" ] || { echo "kobs_imgverify: no such image: $img"; exit 2; }; IMGS+=("$(readlink -f "$img")"); done
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/root/tmp"; ln -s "$ROOT/lib" "$T/root/lib"
python3 -I - "$ROOT/usr/bin/kobs-ng" "$T/kobs-ng" <<'PY' || exit 1
import sys
b = bytearray(open(sys.argv[1], "rb").read())
assert b.count(b"/proc/cpuinfo\0") == 1, "expected exactly one /proc/cpuinfo string"
i = b.find(b"/proc/cpuinfo\0"); b[i:i+14] = b"/tmp/kcpuinfo\0"
open(sys.argv[2], "wb").write(b)
PY
chmod 755 "$T/kobs-ng"
printf 'Processor\t: ARM926EJ-S rev 5 (v5l)\nHardware\t: Freescale MX23 (emulated for kobs-ng imgverify)\n' > "$T/root/tmp/kcpuinfo"
fails=0
for img in "${IMGS[@]}"; do
  out="$(cd "$T" && qemu-arm-static -L "$T/root" "$T/kobs-ng" imgverify -v "$img" 2>&1)"; rc=$?
  if [ $rc -eq 0 ] && printf '%s' "$out" | grep -q "is a valid bootstream for key '00000000000000000000000000000000'"; then
    echo "  ok    $(basename "$img"): the unit's kobs-ng imgverify: valid bootstream for the zero key"
  else
    echo "  FAIL  $(basename "$img"): the unit's kobs-ng imgverify (rc $rc): $(printf '%s' "$out" | tail -2 | tr '\n' ' ')"; fails=$((fails+1))
  fi
done
[ $fails -eq 0 ] && echo "KOBS IMGVERIFY PASSED" || echo "KOBS IMGVERIFY FAILED ($fails)"
exit $fails
