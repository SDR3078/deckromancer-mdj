#!/usr/bin/env bash
# armcount.sh — exact ARMv5 instruction counts for a player binary under qemu-arm (no cycle model: the
# instruction count is what the box's 360 MHz ARM926 has to execute; memory stalls come on top).
#   bash player/bench/armcount.sh BIN.armv5 [args...]   prints the total and the top functions when BIN has symbols
# Build the binary with -g for the per-function table (the shipped .armv5 files are stripped):
#   $ARM -g -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o /tmp/cpu_bench_sym.armv5 bench/cpu_bench.c $MAD src/atomics_mt.c -lm   (from player/)
#   bash player/bench/armcount.sh /tmp/cpu_bench_sym.armv5 ui ANLZ.EXT ANLZ.DAT export.pdb 100
# Subtract a run with 0 frames/seconds for the per-frame / per-second cost (the load is in both).
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; BIN="${1:?binary}"; shift
TB="${TMPDIR:-/tmp}/mdj_tbcount_$(id -u)"                       # built outside the tree (some mounts drop exec bits)
{ [ -x "$TB" ] && [ "$TB" -nt "$HERE/tbcount.c" ]; } || gcc -O2 -o "$TB" "$HERE/tbcount.c" || exit 1
NM=$(mktemp); nm -n "$BIN" 2>/dev/null > "$NM" || true
qemu-arm-static -d exec,nochain,in_asm -D /dev/fd/3 "$BIN" "$@" 3>&1 >/dev/null 2>/dev/null | "$TB" "$NM"
rm -f "$NM"
