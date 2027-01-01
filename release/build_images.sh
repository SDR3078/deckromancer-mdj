#!/usr/bin/env bash
# build_images.sh — the five ARM binaries and both flashable images from this tree, built exactly as verify.sh §2–§3
# builds them, into a new directory outside the tree. The player is built twice and compared (the cross-build must be
# deterministic), and each image's sha256 is compared with its pin in verify.sh (V2_SHA, V3_SHA).
# Building an image does not clear it: docs/RELEASES.md "What it takes to clear an image".
#   release/build_images.sh STOCK.gci OUT_DIR [PREVIOUS_ADDON.gci]
# STOCK.gci: Gemini's cdmpnext_update_6.10.gci (sha256 d0983e3f...). OUT_DIR must not exist yet.
# PREVIOUS_ADDON.gci (optional): the add-on image this build replaces; lists the image members that differ from it
# (a release that changes only the player: usr/bin/mdj_player and etc/mdj_build.txt, nothing else -- unless it changes one of
# the six headers of player/src/common the on-box tools compile too: mdj_input.h and mdj_keymap.h are in mdj_input_test, mdj_lights.h
# and mdj_jogring.h, with the mdj_devguard.h and mdj_thread.h they include, in mdj_output_test; then usr/bin/mdj_input_test or
# usr/bin/mdj_output_test can differ as well, as A59's keymap changes moved mdj_input_test: FINDINGS Addendum 82 §24).
# Toolchain: setup.sh (zig 0.17.0 and zopfli 0.4.3 are pinned: the image hashes depend on both).
# Exit 0: both images built and byte-identical to their pins. Exit 3: both built, but at least one differs from its pin
# (expected for a new release before its hash is pinned; anything else is an error).
set -euo pipefail
export PYTHONDONTWRITEBYTECODE=1
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"
STOCK="$(readlink -f "${1:?usage: release/build_images.sh STOCK.gci OUT_DIR [PREVIOUS_ADDON.gci]}")"
OUT="${2:?usage: release/build_images.sh STOCK.gci OUT_DIR [PREVIOUS_ADDON.gci]}"; PREV="${3:-}"
[ -e "$OUT" ] && { echo "$OUT exists: give a new directory"; exit 1; }
OUT="$(realpath -m "$OUT")"
case "$OUT/" in "$ROOT"/*) echo "OUT_DIR must be outside the tree (a verify.sh run must find the tree unchanged)"; exit 1;; esac
[ -z "$PREV" ] || { PREV="$(readlink -f "$PREV")"; [ -f "$PREV" ] || { echo "no such image: $3"; exit 1; }; }
[ "$(sha256sum "$STOCK" | cut -c1-64)" = d0983e3f34da41b7f80fc0355935639f7144dc7366fe0973eec08c24844ab630 ] \
  || { echo "$STOCK is not Gemini's stock 6.10 file (sha256 d0983e3f...)"; exit 1; }
[ "$(python3 -I -m ziglang version)" = 0.17.0 ] || { echo "zig 0.17.0 required (setup.sh): the image hashes depend on it"; exit 1; }
[ "$(python3 -I -c 'import importlib.metadata as m; print(m.version("zopfli"))')" = 0.4.3 ] \
  || { echo "zopfli 0.4.3 required (setup.sh): the image hashes depend on it"; exit 1; }
mkdir -p "$OUT"

cd "$ROOT/player"
ZIG="python3 -m ziglang cc"
ARM="$ZIG -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static -std=gnu11 -fwrapv"
PLAYER_ARM="$ARM -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-unwind-tables -fno-asynchronous-unwind-tables"   # ARM, PLAYER_ARM and MAD: verify.sh's own lines; keep them identical
MAD="src/mp3/bit.c src/mp3/fixed.c src/mp3/frame.c src/mp3/huffman.c src/mp3/layer12.c src/mp3/layer3.c src/mp3/stream.c src/mp3/synth.c src/mp3/timer.c src/mp3/version.c"
# as verify.sh §2: the player and mdj_probe link atomics_mt.c (atomic __sync helpers; the probe since Sander's decision of
# 2026-11-13); the three on-box tools keep atomics.c
$PLAYER_ARM -DHAVE_CONFIG_H -Isrc/mp3 -o "$OUT/mdj_player.armv5" src/mdj_player.c $MAD src/atomics_mt.c -lpthread
$PLAYER_ARM -DHAVE_CONFIG_H -Isrc/mp3 -o "$OUT/mdj_player.again" src/mdj_player.c $MAD src/atomics_mt.c -lpthread
cmp "$OUT/mdj_player.armv5" "$OUT/mdj_player.again" || { echo "the player's cross-build is not deterministic"; exit 1; }
rm "$OUT/mdj_player.again"; echo "player: deterministic (built twice, identical)"
$ARM -o "$OUT/mdj_probe.armv5" onbox/mdj_probe.c src/atomics_mt.c -lm
$ARM -o "$OUT/mdj_netd.armv5" onbox/mdj_netd.c src/atomics.c -lm
$ARM -Isrc -o "$OUT/mdj_input_test.armv5" onbox/mdj_input_test.c src/atomics.c -lm
$ARM -Isrc -o "$OUT/mdj_output_test.armv5" onbox/mdj_output_test.c src/atomics.c -lm

cd "$ROOT"
python3 -I -B firmware/build_instrument_fw.py "$STOCK" -o "$OUT/mdj_instrument_v2.gci" --probe "$OUT/mdj_probe.armv5" \
  > "$OUT/instrument.log" 2>&1 && grep -q 'RESULT: ALL OK' "$OUT/instrument.log" \
  || { tail -20 "$OUT/instrument.log"; echo "the instrumentation image did not build"; exit 1; }
python3 -I -B firmware/build_addon_fw.py "$STOCK" -o "$OUT/mdj_addon.gci" --player "$OUT/mdj_player.armv5" \
  --netd "$OUT/mdj_netd.armv5" --input-test "$OUT/mdj_input_test.armv5" --output-test "$OUT/mdj_output_test.armv5" \
  > "$OUT/addon.log" 2>&1 && grep -q 'RESULT: ALL OK' "$OUT/addon.log" \
  || { tail -20 "$OUT/addon.log"; echo "the add-on image did not build (over the initramfs cap? see addon.log)"; exit 1; }
sed -n 's/^\[zopfli\]/add-on image: initramfs gzip/p' "$OUT/addon.log"

V2=$(sed -n 's/^V2_SHA=\([0-9a-f]\{64\}\).*/\1/p' verify.sh); V3=$(sed -n 's/^V3_SHA=\([0-9a-f]\{64\}\).*/\1/p' verify.sh)
differs=0
for pair in "mdj_instrument_v2.gci:$V2:V2_SHA" "mdj_addon.gci:$V3:V3_SHA"; do
  f=${pair%%:*}; rest=${pair#*:}; pin=${rest%%:*}; var=${rest#*:}
  h=$(sha256sum "$OUT/$f" | cut -c1-64)
  if [ "$h" = "$pin" ]; then echo "$f  $h  == $var in verify.sh (byte-identical to the pinned image)"
  else echo "$f  $h  DIFFERS from $var ${pin:0:8}...: a new image — pin it and clear it (docs/RELEASES.md) before anyone flashes it"; differs=1; fi
done

if [ -n "$PREV" ]; then
  (cd firmware && python3 -I -B - "$PREV" "$OUT/mdj_addon.gci" <<'PY'
import sys
sys.path.insert(0, ".")
import initramfs_rebuild as IR
a = IR.last_members(open(sys.argv[1], "rb").read()); b = IR.last_members(open(sys.argv[2], "rb").read())
diff = sorted(p for p in set(a) | set(b) if a.get(p) != b.get(p))
print(f"members: {len(a)} in the previous add-on image, {len(b)} in this one; differing: {diff}")
PY
  )
fi
(cd "$OUT" && sha256sum mdj_instrument_v2.gci mdj_addon.gci *.armv5 > SHA256SUMS && cat SHA256SUMS)
[ "$differs" = 0 ] || { echo "exit 3: an image differs from its pin in verify.sh"; exit 3; }
