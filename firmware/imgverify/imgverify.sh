#!/usr/bin/env bash
#
# imgverify.sh — independent two-layer verification of Gemini MDJ-900/500 custom
# firmware .gci images, BEFORE any userspace runs:
#
#   L0  i.MX23 mask-ROM acceptance of the SB v2 boot stream
#       (Rockbox sbtoelf, built from vendored source, run with the zero key)
#       + an independent tomcrypt decrypt and a byte/instruction diff vs stock.
#   L1  Linux 2.6.31 kernel initramfs unpack (the REAL unpack_to_rootfs() + gunzip,
#       vendored and compiled, run over the image's embedded __initramfs).
#
# No network at run time: every tool is compiled from the vendored sources in this
# directory. Prints PASS/FAIL per check; exits nonzero if ANY check fails.
#
# Usage: imgverify.sh STOCK.gci IMAGE.gci [IMAGE.gci ...]
#   STOCK.gci is the known-good calibration image (must pass every check) and the
#   baseline for the byte diff. The remaining images are the ones under test.
#
set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if [ $# -lt 1 ]; then
  echo "usage: $0 STOCK.gci IMAGE.gci [IMAGE.gci ...]" >&2; exit 2
fi
STOCK="$1"; shift
IMAGES=("$@")
for f in "$STOCK" "${IMAGES[@]:-}"; do
  [ -n "${f:-}" ] || continue
  [ -r "$f" ] || { echo "cannot read image: $f" >&2; exit 2; }
done

WORK="$(mktemp -d)"
export IMGV_BUILD="$WORK/build"
FAILS=0
pass(){ printf '  PASS  %s\n' "$*"; }
failf(){ printf '  FAIL  %s\n' "$*"; FAILS=$((FAILS+1)); }
note(){ printf '        %s\n' "$*"; }

echo "=== BUILD (from vendored sources; no network) ==="
if ! bash "$HERE/build.sh" | sed 's/^/  /'; then
  echo "build failed; see $WORK/build/build.log" >&2
  FAILS=$((FAILS+1))
fi
B="$WORK/build"
for t in sbtoelf sbtoelf_legacy sbsecdump initramfs_harness; do
  [ -x "$B/$t" ] || { echo "  missing tool: $t" >&2; FAILS=$((FAILS+1)); }
done
[ -x "$B/initramfs_harness" ] || { echo "build incomplete, aborting" >&2; exit 1; }

# ---------- L1 harness self-test (known-answer: hardlink / last-wins / symlink) ----------
echo
echo "=== L1 harness self-test (paths the images don't contain) ==="
python3 -I "$HERE/harness/make_selftest_cpio.py" "$B/selftest.blob" >/dev/null
mkdir -p "$B/root_selftest"
"$B/initramfs_harness" "$B/selftest.blob" "$B/root_selftest" "$B/selftest.oplog" >/dev/null 2>&1
if python3 - "$B/root_selftest" <<'PY'
import os,sys,stat
r=sys.argv[1]; ok=True
a=os.lstat(r+"/hl_a"); b=os.lstat(r+"/hl_b")
ok &= a.st_ino==b.st_ino and a.st_nlink==2 and open(r+"/hl_a","rb").read()==b"LINKED\n"==open(r+"/hl_b","rb").read()
d=os.lstat(r+"/dup"); ok &= stat.S_IMODE(d.st_mode)==0o755 and open(r+"/dup","rb").read()==b"SECOND\n"
ok &= os.readlink(r+"/lnk")=="dir/file"
sys.exit(0 if ok else 1)
PY
then pass "hardlink maybe_link (colliding dev/ino) -> one inode; last-wins; symlink"
else failf "harness self-test (hardlink/last-wins/symlink)"; fi

# ---------- decrypt + calibrate CAP from stock ----------
echo
echo "=== calibration (stock) ==="
"$B/sbsecdump" "$STOCK" "$B/stock.sec" > "$B/stock.secdump" 2>&1 || true
CAP="$(python3 -I "$HERE/harness/carve_initramfs.py" "$B/stock.sec" "$B/stock.blob" 2>/dev/null | awk '/^CAP/{print $2}')"
GZOFF="$(python3 -I "$HERE/harness/carve_initramfs.py" "$B/stock.sec" "$B/stock.blob" 2>/dev/null | awk '/^GZOFF/{print $2}')"
if [ -n "${CAP:-}" ]; then note "kernel LOAD initramfs: GZOFF=$GZOFF  CAP(reserved)=$CAP bytes"
else echo "  cannot calibrate CAP from stock" >&2; FAILS=$((FAILS+1)); CAP=0; fi

# ---------- per-image verification ----------
verify_image() {   # $1 = path, $2 = "stock" | "image"
  local img="$1" kind="$2" tag; tag="$(basename "$img")"
  echo
  echo "=== image: $tag ==="
  local sec="$B/$tag.sec" secdump="$B/$tag.secdump"
  "$B/sbsecdump" "$img" "$sec" > "$secdump" 2>&1
  local secrc=$?

  echo "L0 — i.MX23 ROM acceptance:"
  # Rockbox sbtoelf, zero key: legacy raw (ROM-order walk) and master section mode.
  "$B/sbtoelf_legacy" -d -n -z -r -o "$B/${tag}.l." "$img" > "$B/$tag.sbraw.log" 2>&1; local rawrc=$?
  "$B/sbtoelf"        -d -n -z    -o "$B/${tag}.m." "$img" > "$B/$tag.sbsec.log" 2>&1; local secmode=$?
  if [ $rawrc -eq 0 ] && [ $secmode -eq 0 ]; then
    pass "Rockbox sbtoelf accepts the stream (zero key): header SHA-1, key MAC, all tags/instructions, LOAD CRCs, file SHA-1"
  else
    local why; why="$(grep -m1 -iE 'Bad instruction checksum|crc error|Bad header|No valid key|File SHA-1 error|Unknown instruction' "$B/$tag.sbraw.log" "$B/$tag.sbsec.log" 2>/dev/null | sed 's/^.*log://')"
    failf "Rockbox sbtoelf REJECTS the stream: ${why:-see $B/$tag.sbraw.log}"
  fi

  # independent header/file SHA-1 + zero-key DEK (tomcrypt), robust even when sbtoelf aborts
  grep -q '^HDR_SHA1 OK'  "$secdump" && pass "header SHA-1 [independent tomcrypt]" || failf "header SHA-1 [independent]"
  if grep -q '^KEY_SLOT'  "$secdump"; then pass "zero-key DEK unwrap [independent]  ($(grep '^KEY_SLOT' "$secdump"))"
  else failf "zero-key DEK unwrap [independent]"; fi

  # per-instruction checksum + LOAD CRC + byte diff vs stock (independent)
  python3 -I "$HERE/harness/diff_sections.py" "$B/stock.sec" "$sec" > "$B/$tag.diff.log" 2>&1
  local diffrc=$?
  if grep -q 'instruction checksum wrong' "$B/$tag.diff.log"; then
    failf "per-instruction checksum (i.MX23 seed 0x5a) [independent]"
    grep 'instruction checksum wrong' "$B/$tag.diff.log" | sed 's/^ *\[FINDING\] */        -> /'
  else pass "per-instruction checksum, seed 0x5a [independent]"; fi
  if grep -q 'LOAD CRC wrong' "$B/$tag.diff.log"; then
    failf "LOAD CRC-32 [independent]"; grep 'LOAD CRC wrong' "$B/$tag.diff.log" | sed 's/^ *\[FINDING\] */        -> /'
  else pass "LOAD CRC-32 [independent]"; fi
  if grep -q '^FILE_SHA1 OK' "$secdump"; then pass "final file SHA-1 trailer [independent]"
  else failf "final file SHA-1 trailer [independent]  (stale/not recomputed by the packer)"; fi

  if [ "$kind" = image ]; then
    # byte diff vs stock: only initramfs gzip + the LOAD crc/chk fields may differ
    local other; other="$(grep -oE 'OTHER=[0-9]+' "$B/$tag.diff.log" | head -1 | cut -d= -f2)"
    if [ "${other:-1}" = 0 ] && grep -q 'head (payload..gzip) identical: OK' "$B/$tag.diff.log" \
         && grep -q 'tail  (gzip..payload-end) identical: OK' "$B/$tag.diff.log"; then
      pass "byte diff vs stock confined to initramfs gzip (+ LOAD crc/chk fields); nothing else moved"
      note "$(grep -oE 'byte diff vs stock:.*OTHER=[0-9]+' "$B/$tag.diff.log" | head -1)"
    else
      failf "byte diff vs stock has unexpected regions (OTHER=${other:-?})"
      grep '\[FINDING\] unexpected diff' "$B/$tag.diff.log" | head -8 | sed 's/^ *\[FINDING\] */        -> /'
    fi
  fi

  echo "L1 — kernel initramfs unpack (real Linux 2.6.31):"
  local carve="$B/$tag.carve.log"
  python3 -I "$HERE/harness/carve_initramfs.py" "$sec" "$B/$tag.blob" --cap "$CAP" > "$carve" 2>&1
  if grep -q '^CARVE_OK 1' "$carve" && grep -q '^FLG_OK 1' "$carve" && grep -q '^TRAILER_PAD_OK 1' "$carve"; then
    pass "carve __initramfs: $(awk '/^GZOFF/{g=$2}/^GZLEN/{l=$2}/^FLG /{f=$2}/^PAD_LEN/{p=$2}END{printf "GZOFF=%s gzip=%s FLG=%s pad=%s(zero)",g,l,f,p}' "$carve"); gzip flags handled by 2.6.31 gunzip, trailing pad clean"
  else
    failf "carve __initramfs / gzip flags / trailing padding"; grep -E 'ERROR|FLG|TRAILER_PAD' "$carve" | sed 's/^/        /'
  fi
  rm -rf "$B/root_$tag"; mkdir -p "$B/root_$tag"
  "$B/initramfs_harness" "$B/$tag.blob" "$B/root_$tag" "$B/$tag.oplog" > "$B/$tag.unpack.log" 2>&1
  if grep -q '^UNPACK OK' "$B/$tag.unpack.log"; then
    pass "kernel unpack_to_rootfs: clean (no 'junk in compressed archive' / 'uncompression error' / panic)"
  else
    failf "kernel unpack_to_rootfs"; grep -E 'UNPACK (FAIL|panic)|message' "$B/$tag.unpack.log" | sed 's/^/        -> /'
  fi
  python3 -I "$HERE/harness/compare_tree.py" "$B/$tag.blob" "$B/root_$tag" > "$B/$tag.tree.log" 2>&1
  if grep -q 'RESULT: OK' "$B/$tag.tree.log"; then
    pass "unpacked tree == independent cpio read (type/perm/size/sha256/symlink); last-writer-wins holds"
    note "$(grep 'UNPACKED rootfs' "$B/$tag.tree.log" | sed 's/^ *//')"
    grep -E 'kernel==LAST member' "$B/$tag.tree.log" | sed 's/^ */        last-wins: /'
    grep -E 'uncreatable cpio member' "$B/$tag.tree.log" >/dev/null && note "$(grep -A1 'uncreatable cpio member' "$B/$tag.tree.log" | tail -1 | sed 's/^ *//') (kernel skips it too; benign)"
  else
    failf "unpacked tree vs cpio read"; grep '\[FINDING\]' "$B/$tag.tree.log" | head -8 | sed 's/^ *\[FINDING\] */        -> /'
  fi
}

verify_image "$STOCK" stock
for im in "${IMAGES[@]:-}"; do [ -n "${im:-}" ] && verify_image "$im" image; done

echo
echo "=== SUMMARY ==="
if [ "$FAILS" -eq 0 ]; then
  echo "ALL CHECKS PASSED"
  # keep the work dir only on failure
  rm -rf "$WORK"
  exit 0
else
  echo "$FAILS CHECK(S) FAILED  (logs: $WORK/build)"
  exit 1
fi
