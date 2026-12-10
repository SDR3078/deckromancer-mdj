#!/usr/bin/env bash
# extract_rootfs.sh — unpack a firmware image's root filesystem the way the unit's own kernel does: the image is
# decrypted by the independent tomcrypt decryptor (imgverify/harness/sbsecdump.c), the __initramfs blob is carved
# out of the kernel LOAD, and the vendored Linux 2.6.31 unpack_to_rootfs() + gunzip write the tree (symlinks,
# device nodes, modes and owners as on the box; a later member of a path replaces an earlier one).
# The tests use the stock tree for the box's own binaries: BusyBox 1.15 (ash + applets), kobs-ng, the stock rc.local.
#   usage: extract_rootfs.sh IMAGE.gci OUTDIR        (needs gcc; device nodes need root)
set -eu
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMG="${1:?image}"; OUT="${2:?output directory}"
[ -e "$OUT" ] && { echo "extract_rootfs: $OUT exists; refusing to write into it" >&2; exit 2; }
B="$(mktemp -d)"; trap 'rm -rf "$B"' EXIT
IMGV_BUILD="$B" bash "$HERE/imgverify/build.sh" > "$B/build.out" 2>&1 || { cat "$B/build.out" >&2; exit 1; }
"$B/sbsecdump" "$IMG" "$B/sec" > "$B/secdump.txt" 2>&1 || { cat "$B/secdump.txt" >&2; exit 1; }
python3 -I "$HERE/imgverify/harness/carve_initramfs.py" "$B/sec" "$B/blob" > "$B/carve.txt" 2>&1 || { cat "$B/carve.txt" >&2; exit 1; }
mkdir -p "$OUT"
"$B/initramfs_harness" "$B/blob" "$OUT" "$B/oplog" > "$B/unpack.txt" 2>&1 || { cat "$B/unpack.txt" >&2; exit 1; }
grep -q '^UNPACK OK' "$B/unpack.txt" || { cat "$B/unpack.txt" >&2; exit 1; }
[ -x "$OUT/bin/busybox" ] || { echo "extract_rootfs: no /bin/busybox in the unpacked tree" >&2; exit 1; }
echo "extract_rootfs: $(find "$OUT" | wc -l) entries under $OUT ($(grep -m1 '^UNPACK OK' "$B/unpack.txt"))"
