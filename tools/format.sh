#!/usr/bin/env bash
# format.sh — lays out the player's C and the C of its tests: one step a line, as .clang-format says.
#
#   tools/format.sh [FILE ...]          these files, or all of them
#   tools/format.sh --check [FILE ...]  changes nothing: names each file that is not laid out so, with the first line of it that is not, and
#                                       ends with 1 if there is one (the gate's check source.format)
#   tools/format.sh --files             the names of all of them: the C in the folders below, without what .clang-format-ignore leaves alone
#   tools/format.sh --selftest WORK     tried on a small tree in this folder, which must not be there yet (the gate's check format.self)
#
# It works with clang-format 22.1.8, which setup.sh fetches, and no other: each version breaks some lines at other places. CLANG_FORMAT=PROGRAM
# says where one lies. Lines that must keep a layout of their own stand between `// clang-format off: why` and `// clang-format on`.
set -u
SELF="$(realpath -- "$0")"
FOLDERS="player tools"
TOOL="${CLANG_FORMAT:-${HOME:-}/.cache/mdj/clang-format-22.1.8/clang-format}"

stop() {
  echo "format.sh: $*" >&2
  exit 2
}

# --- the files ----------------------------------------------------------------------------------------------------------

# all the C of the folders, and those of it that are left alone
every_file() { find $FOLDERS -name '*.[ch]' | LC_ALL=C sort; }
kept_lines() { awk 'FNR == 1 { off = 0 } /clang-format off/ { off = 1 } off { n++ } /clang-format on/ { off = 0 } END { print n + 0 }' "${FILES[@]}"; }
left_alone() { every_file | xargs -d '\n' "$TOOL" --list-ignored; }

# the names of the files to work on: those that were given, or all that are not left alone
files() {
  local file name all
  all="$(every_file | grep -vxFf <(left_alone; echo "(none)"))"
  [ $# -gt 0 ] || echo "$all"
  for file in "$@"; do
    name="$(realpath --relative-to=. -- "$file")"
    grep -xF -- "$name" <<< "$all" || stop "$name is none of the files that are laid out (tools/format.sh --files)"
  done
}

# --- their layout -------------------------------------------------------------------------------------------------------

# FILE:LINE of the first place in each file that is not laid out so. Whatever else the program says is shown as it is, and is no pass
not_so() {
  local said code
  said="$("$TOOL" --style=file:.clang-format --dry-run -Werror --ferror-limit=1 "${FILES[@]}" 2>&1)"
  code=$?
  [ $code != 0 ] || [ -n "$said" ] || return
  sed -nE 's/^([^ :]+:[0-9]+):[0-9]+: error: code should be clang-formatted .*$/\1/p' <<< "$said" | grep . ||
    printf 'clang-format ended with %d and said:\n%s\n' "$code" "$said"
}

check() {
  local wrong
  wrong="$(not_so)"
  if [ -n "$wrong" ]; then
    echo "not laid out as .clang-format says, from this line on (tools/format.sh does it):"
    sed 's/^/  /' <<< "$wrong"
    exit 1
  fi
  echo "${#FILES[@]} files are laid out as .clang-format says"
  # (how much is left as it was written: the gate pins this line, so that it does not grow unseen)
  echo "FORMAT RIGHT: $(left_alone | wc -l) files are left alone, and $(kept_lines) lines in the others"
}

lay_out() {
  local wrong _turn
  wrong="$(not_so)"
  for _turn in 1 2 3 4 5 6; do                           # (what it made of a line can let it do better on the next)
    [ -n "$wrong" ] || return 0
    "$TOOL" --style=file:.clang-format -i "${FILES[@]}" || stop "clang-format failed"
    wrong="$(not_so)"
  done
  stop "clang-format changes its own result each time: $wrong"
}

# --- the selftest -------------------------------------------------------------------------------------------------------

CASES=0
FAILS=0

# try WHAT CODE WORDS COMMAND...: the command must end so and say these words
try() {
  local what="$1" code="$2" words="$3" said
  shift 3
  said="$("$@" 2>&1)"
  if [ $? = "$code" ] && grep -qF -- "$words" <<< "$said"; then
    echo "  ok    $what"
  else
    echo "  FAIL  $what"
    sed 's/^/        /' <<< "$said"
    FAILS=$((FAILS + 1))
  fi
  CASES=$((CASES + 1))
}

selftest() {
  local tree="$1" here
  here="$(dirname "$SELF")/.."
  mkdir -p "$(dirname "$tree")" && mkdir "$tree" 2> /dev/null || stop "--selftest takes a folder that is not there yet"
  mkdir -p "$tree"/player/{src/common,src/mp3,tests,bench} "$tree/tools/oldkernel"
  cp "$here/.clang-format" "$here/.clang-format-ignore" "$tree/"
  cp "$SELF" "$tree/tools/"
  cd "$tree" || exit 2
  printf 'int two(void) {\n  int a = 1;\n  return a + 1;\n}\n' > player/src/good.h
  printf 'int one(void){ int a=1; return a; }\n' | tee player/src/mp3/bit.c > player/src/common/mdj_fonts.h
  try "one step a line, and two files that are left alone" 0 "FORMAT RIGHT: 2 files are left alone, and 0 lines" bash tools/format.sh --check
  printf 'int two(void) {\n  int a = 1; return a + 1;\n}\n' > player/tests/bad.c
  try "two steps on a line are told by file and line" 1 "  player/tests/bad.c:2" bash tools/format.sh --check
  try "... and of the files that were named, only theirs" 0 "FORMAT RIGHT" bash tools/format.sh --check player/src/good.h
  try "it lays them out" 0 "" bash tools/format.sh
  try "... as the good one is" 0 "" cmp player/src/good.h player/tests/bad.c
  printf '// clang-format off: a table\nint few[]={1,2};\n// clang-format on\n' > player/bench/kept.c
  try "a place that keeps a layout of its own is counted, line by line" 0 "and 3 lines in the others" bash tools/format.sh --check
  printf 'int a;\n/* clang-format off */\nint few[]={1,2};\n' > player/bench/rest.c
  try "... and the rest of a file, by the formatter's other word for it" 0 "and 5 lines in the others" bash tools/format.sh --check
  rm player/bench/rest.c
  mkdir player/lib
  cp player/src/common/mdj_fonts.h player/lib/new.h
  try "a file in a new folder of the player" 1 "  player/lib/new.h:1" bash tools/format.sh --check
  rm -r player/lib
  printf '/*%s */\nint a;\n' "$(printf ' word%.0s' {1..30})" > tools/oldkernel/wide.c
  try "a comment that is wider than a line" 1 "  tools/oldkernel/wide.c:1" bash tools/format.sh --check
  rm tools/oldkernel/wide.c
  try "a file that is left alone is not laid out by its name either" 2 "none of the files" bash tools/format.sh player/src/mp3/bit.c
  echo "NoSuchSetting: 1" >> .clang-format
  try "settings that cannot be read are no pass" 1 "clang-format ended with 1" bash tools/format.sh --check
  rm .clang-format
  try "... nor are none" 1 "clang-format ended with 1" bash tools/format.sh --check
  printf '#!/bin/sh\necho "clang-format version 19.1.1"\n' > other
  chmod +x other
  try "another version is refused" 2 "is not clang-format 22.1.8" env CLANG_FORMAT="$PWD/other" bash tools/format.sh --check
  printf '#!/bin/sh\necho "clang-format version 22.1.80"\n' > other
  try "... and one whose number only begins so" 2 "is not clang-format 22.1.8" env CLANG_FORMAT="$PWD/other" bash tools/format.sh --check
  [ $FAILS = 0 ] || { echo "FORMAT SELFTEST FAILED: $FAILS of $CASES cases"; exit 1; }
  echo "FORMAT SELFTEST PASSED: $CASES cases"
}

# --- the call -----------------------------------------------------------------------------------------------------------

MODE=lay_out
case "${1:-}" in
  --check | --files | --selftest)
    MODE="${1#--}"
    shift
    ;;
  -*) stop "no option $1 (--check, --files, --selftest)" ;;
esac
[ "$("$TOOL" --version 2> /dev/null)" = "clang-format version 22.1.8" ] || stop "$TOOL is not clang-format 22.1.8 (setup.sh fetches it)"
if [ $MODE = selftest ]; then
  selftest "$(realpath -m -- "${1:?a folder for --selftest}")"
  exit 0
fi
GIVEN=()
for file in "$@"; do GIVEN+=("$(realpath -- "$file")") || exit 2; done
cd "$(dirname "$SELF")/.." || exit 2
NAMES="$(files ${GIVEN[@]+"${GIVEN[@]}"})" || exit 2
if [ $MODE = files ]; then
  echo "$NAMES"
  exit 0
fi
mapfile -t FILES <<< "$NAMES"
$MODE
