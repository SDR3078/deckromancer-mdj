#!/usr/bin/env bash
# build.sh TREE OUT — the programs of tests.txt for the unit's processor, with verify.sh's compiler and flags, into OUT; and
# OUT/run.sh, which runs them all in the emulated machine. Needs setup.sh's toolchain. Writes nothing in TREE.
# verify.sh runs it too (oldkernel.programs), so that the list and these programs stay in step with the tests.
set -euo pipefail
export PYTHONDONTWRITEBYTECODE=1
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$1" && pwd)
mkdir -p "$2"
OUT=$(cd "$2" && pwd)
ARM="python3 -m ziglang cc -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static -std=gnu11 -fwrapv"
WHOLE="-DHAVE_CONFIG_H -Isrc -Isrc/mp3"
MAD="src/mp3/bit.c src/mp3/fixed.c src/mp3/frame.c src/mp3/huffman.c src/mp3/layer12.c"
MAD="$MAD src/mp3/layer3.c src/mp3/stream.c src/mp3/synth.c src/mp3/timer.c src/mp3/version.c"
OWN="-Wall -Wextra -Werror"                  # (this folder's own programs)
cd "$TREE/player"

$ARM $OWN -o "$OUT/slowclock" "$HERE/slowclock.c"
: > "$OUT/run.sh"
while IFS='|' read -r name kind args line; do
  name=$(echo $name)
  kind=$(echo $kind)
  args=$(echo $args)
  line=$(echo $line)
  case "$name" in ""|"#"*) continue;; esac
  [ -n "$line" ] || { echo "tests.txt: $name: no line that says it passed"; exit 1; }
  program=${name%%+*}
  if [ ! -e "$OUT/$program" ]; then
    case $kind in
      plain) $ARM -Isrc -o "$OUT/$program" "tests/$program.c" src/atomics_mt.c -lpthread -lm;;
      whole) $ARM $WHOLE -o "$OUT/$program" "tests/$program.c" $MAD src/atomics_mt.c -lpthread -lm;;
      here)  $ARM $OWN -Isrc -o "$OUT/$program" "$HERE/$program.c";;
      *) echo "tests.txt: $name: built how? \"$kind\""; exit 1;;
    esac
  fi
  args=${args//\{w\}//tmp/$name}
  args=${args//\{d\}//t/tests/testdata}
  args=${args//\{s\}//tmp/stick}
  echo "run '$name' '$line' /t/$program $args" >> "$OUT/run.sh"
done < "$HERE/tests.txt"
python3 -I -B tests/synth_stick.py "$OUT/stick" --long 120 > /dev/null
programs=$(find "$OUT" -maxdepth 1 -type f -perm -u+x ! -name run.sh ! -name slowclock | wc -l)
echo "OLD KERNEL PROGRAMS BUILT: $programs, for $(wc -l < "$OUT/run.sh") runs"
