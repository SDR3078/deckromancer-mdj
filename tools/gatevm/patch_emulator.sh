#!/bin/sh
# patch_emulator.sh — the CDJ emulator's side of the gate VM's lock (DECISIONS Q165; README.md here): each of its four
# entry scripts re-runs itself under `vm-exclusive cdj` unless it already holds the lock as cdj, so that the emulator,
# its build and its decks hold the lock while they run.
#   sh patch_emulator.sh DIR           patch: the line becomes line 2 of each script, right after its shebang, and every
#                                      other line that names vm-exclusive is taken out (earlier copies of the line, and
#                                      the first form of 2026-11-26 however it was written: the gate VM's own copy ended
#                                      in a comment). Running it again changes nothing.
#   sh patch_emulator.sh --check DIR   exit 0 when all four carry the line as line 2 and no other line names vm-exclusive
#                                      (tools/vm_quiet_check.py --entry-check DIR: the test verify.sh makes at its start
#                                      and its end, for cdj/cdj-nxs2 of every home folder)
# The line is kept in one place, tools/vm_quiet_check.py (ENTRY_LINE; --entry-line prints it): this script takes it from
# the tree it is in, so run it from the tree. DIR is the emulator's clone (on the gate VM ~/cdj/cdj-nxs2); run it as the
# user who owns it. Patch again after the emulator is updated (a git pull can take the line out: --check tells, and
# verify.sh refuses to run until it is back). Each file is rewritten in place (its mode and owner kept), and only when it
# changes.
# Exit: 0 done (or patched, with --check); 1 not patched (--check); 64 usage; 66 a script missing, unreadable or
# without a shebang (nothing patched then); 69 the line could not be read from tools/vm_quiet_check.py (nothing patched).
set -u
SCRIPTS="setup.sh build.sh start.sh scripts/run/rig.sh"
check=0; [ "${1:-}" = --check ] && { check=1; shift; }
[ $# = 1 ] && [ -d "$1" ] || { echo "usage: patch_emulator.sh [--check] EMULATOR_DIR" >&2; exit 64; }
CHK=$(cd "$(dirname "$0")/../.." && pwd)/tools/vm_quiet_check.py
LINE=$(python3 -I "$CHK" --entry-line) && case $LINE in *vm-exclusive*) true ;; *) false ;; esac ||
  { echo "patch_emulator.sh: $CHK gave no line naming vm-exclusive: run this script from a whole tree" >&2; exit 69; }
for s in $SCRIPTS; do
  f=$1/$s
  [ -f "$f" ] && [ -r "$f" ] && head -n 1 "$f" | grep -q '^#!' || { echo "patch_emulator.sh: $f is missing, unreadable or has no shebang" >&2; exit 66; }
done
[ $check = 1 ] && exec python3 -I "$CHK" --entry-check "$1"
for s in $SCRIPTS; do
  f=$1/$s
  tmp=$(mktemp) || exit 1
  LINE=$LINE awk 'NR == 1 { print; print ENVIRON["LINE"]; next } index($0, "vm-exclusive") == 0 { print }' "$f" > "$tmp" || { rm -f "$tmp"; exit 1; }
  if cmp -s "$tmp" "$f"; then echo "already patched: $f"
  else cat "$tmp" > "$f" || { rm -f "$tmp"; exit 1; }; echo "patched now: $f"; fi
  rm -f "$tmp"
done
exit 0
