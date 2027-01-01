#!/usr/bin/env bash
# check.sh — every test of this project that needs nothing but this repository, with one command.
#
#   ./check.sh                                 all of them: more than two hours
#   ./check.sh --quick                         those that say most in under five minutes (the first time more: the compiler makes its libraries)
#   ./check.sh --list                          what would run, and what is left out and why; nothing runs
#   ./check.sh cdmpnext_update_6.10.gci        with Gemini's own update file, those that need only that file as well
#
# It needs the toolchain (setup.sh, once), no root and no network, and it writes nothing into this folder. The tests are the release gate's own
# checks. verify.sh has each under a name, says what it needs and runs it: ./verify.sh --only NAME runs one alone, and docs/gate-checks.md says
# what it proves. So nothing is written twice, and a new check of the gate is in here by itself. They run one after the other, for some speak to
# each other over fixed ports and many measure time.
#
# Exit code 0: every check that ran passed, some perhaps only when they ran once more by themselves, for one that measures time can fail on a busy
# machine: the line with the result counts those, and names them below. 1: at least one failed. 2: the run could not begin or broke off, and the
# last line says why.
# It clears nothing for a unit. Only a whole release run does, with the owner's files and an independent review (docs/SAFETY.md, docs/RELEASES.md).
set -u
cd "$(dirname "$0")" || exit 2

stop() {
  echo "check.sh: $*" >&2
  exit 2
}

# --- the call -----------------------------------------------------------------------------------------------------------

QUICK=0
LIST=0
STOCK=""
for word in "$@"; do
  case "$word" in
    --quick) QUICK=1 ;;
    --list) LIST=1 ;;
    -h | --help)
      sed -n '2,/^set/s/^# \{0,1\}//p' "$0"
      exit 0
      ;;
    -*) stop "no option $word (--quick, --list)" ;;
    *)
      [ -z "$STOCK" ] || stop "one file at most: Gemini's cdmpnext_update_6.10.gci"
      [ -f "$word" ] || stop "$word is not there"
      STOCK="$(readlink -f "$word")"
      ;;
  esac
done
if [ -n "$STOCK" ]; then
  [ $QUICK = 0 ] || stop "--quick takes no file: none of its checks needs Gemini's"
  sum="$(sed -n 's/^STOCK_SHA=\([0-9a-f]*\)$/\1/p' verify.sh)"
  [ "$(sha256sum < "$STOCK" | cut -c1-64)" = "$sum" ] || stop "$STOCK is not Gemini's cdmpnext_update_6.10.gci (its sha256 is another)"
fi

# --- which checks run here ----------------------------------------------------------------------------------------------

# whether this machine has what the gate's list names as a check's need. A word that is not here is one that nobody but the owner has,
# or that asks for a machine of its own
has() {
  case "$1" in
    qemu) command -v qemu-arm-static ;;
    ffmpeg) command -v ffmpeg ;;
    "the Spleen fonts") [ -d "${SPLEEN:-$HOME/.cache/mdj/spleen-2.1.0}" ] ;;
    clang-format) [ -x "${CLANG_FORMAT:-$HOME/.cache/mdj/clang-format-22.1.8/clang-format}" ] ;;
    "Gemini's file") [ -n "$STOCK" ] ;;
    root) [ "$(id -u)" = 0 ] ;;
    "real-time priority") chrt -f 45 true ;;
    "a nice value of 9 at most") [ "$(nice -n -20 nice)" -le 9 ] ;;
    *) false ;;
  esac > /dev/null 2>&1
}

GATE_LIST="$(./verify.sh --list)"
[ $? = 99 ] || stop "verify.sh --list broke off: what it says is above"

# the quick part: of the checks that need nothing but the compilers those that took less than QUICK_SECONDS in the last release run (one that is
# newer is in), without the same tests again as 32-bit programs, for the unit or under a sanitizer alone. Beside them QUICK_TOO, two slower ones
# that look at the whole player: its screens, and presses on its buttons. Those of NOT_QUICK need others that take 40 seconds, and the last of
# them, by the gate's list, one that takes nearly five minutes. Together under four minutes on the computer of that release run
QUICK_SECONDS=6
QUICK_TOO="screens.pc deck_check.host"
NOT_QUICK="lockalloc.calls lockalloc.pause settings.host"
SLOW="$(sed -nE 's/^  PASS  ([a-z0-9_.]+): .*\(([0-9]+)\.[0-9] s\)$/\2 \1/p' logs/verify_addon.txt | awk -v least=$QUICK_SECONDS '$1 >= least {print $2}')"
for name in $QUICK_TOO $NOT_QUICK; do
  grep -q "^  $name " <<< "$GATE_LIST" || stop "the quick part names $name, and verify.sh has no such check"
done
in_quick() {                # NAME NEEDS
  case "$1" in
    *arm* | *x32* | *asan* | *tsan* | *.san | *fuzz*) return 1 ;;
  esac
  [[ " $NOT_QUICK " != *" $1 "* ]] || return 1
  [[ " $QUICK_TOO " != *" $1 "* ]] || return 0
  [ -z "$2" ] && ! grep -qxF "$1" <<< "$SLOW"
}

RUN=()                      # the names of the checks to run
declare -A LEFT=()          # why others are left out: their names
while IFS='|' read -r name needs; do
  lacks=""
  while read -r need; do
    [ -z "$need" ] || has "$need" || lacks="$lacks, $need"
  done <<< "${needs//, /$'\n'}"
  if [ -n "$lacks" ]; then
    LEFT["${lacks#, }"]+=" $name"
  elif [ $QUICK = 1 ] && ! in_quick "$name" "$needs"; then
    LEFT["more time (--quick)"]+=" $name"
  else
    RUN+=("$name")
  fi
done < <(sed -nE 's/^  ([a-z0-9_]+\.[a-z0-9_]+) .*  \[([^]]*)\]$/\1|\2/p; t; s/^  ([a-z0-9_]+\.[a-z0-9_]+) .*/\1|/p' <<< "$GATE_LIST")
[ ${#RUN[@]} -gt 0 ] || stop "verify.sh --list names no check that can run here"

left_out() {                # what is left out, by reason, the largest group first; with "names" each check by its name
  local why
  for why in "${!LEFT[@]}"; do
    echo "$(wc -w <<< "${LEFT[$why]}")|$why|${LEFT[$why]# }"
  done | sort -t '|' -k1,1rn -k2 | while IFS='|' read -r number why names; do
    printf '  %4d  need %s\n' "$number" "$why"
    [ "${1:-}" != names ] || fold -s -w 110 <<< "$names" | sed 's/^/          /'
  done
}
LEGEND="  (\"The export\" and \"the owner's tracks\" are his own music and rekordbox library, and private. Gemini's file is public: docs/DEVELOPING.md
  §3 says which it is, and ./check.sh FILE takes it. The sessions with network namespaces are timed: they want root and a quiet machine.)"

if [ $LIST = 1 ]; then
  echo "these ${#RUN[@]} checks would run (./verify.sh --list says what each shows):"
  fold -s -w 110 <<< "${RUN[*]}" | sed 's/^/  /'
  echo "these $(wc -w <<< "${LEFT[*]}") are left out:"
  left_out names
  echo "$LEGEND"
  exit 0
fi

# --- the run ------------------------------------------------------------------------------------------------------------

[ "$(python3 -m ziglang version 2> /dev/null)" = 0.17.0 ] && command -v gcc > /dev/null ||
  stop "the toolchain is not here: sudo bash setup.sh, once, on Ubuntu 24.04 (docs/DEVELOPING.md §2)"

# everything is written into this folder. It goes at the end, also when the run is broken off, but for one with a failure to look into
WORK="$(mktemp -d "${TMPDIR:-/tmp}/check.XXXXXXXX")" || stop "no folder can be made in ${TMPDIR:-/tmp}"
# in megabytes: what a run writes (measured for release A65), and the 1,000 that the gate wants free, for a second round beside the first
[ $QUICK = 1 ] && NEEDED=1600 || NEEDED=2900
[ -z "$STOCK" ] || NEEDED=$((NEEDED + 1400))
FREE="$(df -Pm "$WORK" | awk 'NR == 2 {print $4}')"
if [ "$FREE" -lt $NEEDED ]; then
  rmdir "$WORK"
  stop "$FREE MB are free in ${TMPDIR:-/tmp}, and this run needs $NEEDED (TMPDIR=FOLDER ./check.sh takes another folder)"
fi
KEEP=0
trap '[ $KEEP = 1 ] || rm -rf "$WORK"' EXIT
export TMPDIR="$WORK"
SAID="$WORK/said.txt"

# gcc 13's thread checker cannot start where the kernel spreads a program's addresses as widely as Ubuntu 24.04's does (vm.mmap_rnd_bits
# over 28). So the run goes without that spreading, where it may
STILL=(setarch "$(uname -m)" -R)
if ! "${STILL[@]}" true 2> /dev/null; then
  STILL=()
  echo "check.sh: setarch -R is not allowed here, so the checks called .tsan may not start (vm.mmap_rnd_bits: docs/DEVELOPING.md §2)"
fi

# the gate runs these checks and says what it finds, which stays in $SAID; false when it broke off
NAMELESS=0                  # 1: the gate counted a failure that no line with a check's name tells
gate() {
  local name counted asked=()
  for name in "$@"; do asked+=(--only "$name"); done
  "${STILL[@]}" ./verify.sh "${asked[@]}" ${STOCK:+"$STOCK"} 2>&1 | sed -u '1{/^only /d}' | tee "$SAID"
  counted="$(sed -nE 's/^== a run with --only, .*: ([0-9]+) failure\(s\), .*/\1/p' "$SAID")"
  [ -n "$counted" ] || return 1
  [ "$counted" = "$(failed_names | wc -l)" ] || NAMELESS=1
}
failed_names() { sed -nE 's/^  FAIL  ([a-z0-9_]+\.[a-z0-9_]+): .*/\1/p' "$SAID" | sort -u; }

echo "check.sh: ${#RUN[@]} checks, one after the other; $(wc -w <<< "${LEFT[*]}") are left out (./check.sh --list)"
gate "${RUN[@]}" || stop "the run broke off: what it said last is above"
PASSED=$(grep -c '^  PASS  ' "$SAID")
mapfile -t FAILED < <(failed_names)

# a check that measures time can fail on a busy machine: so the few that failed run once more, by themselves
AGAIN=()
if [ ${#FAILED[@]} -gt 0 ] && [ ${#FAILED[@]} -le 10 ]; then
  echo
  echo "check.sh: once more, by themselves: ${FAILED[*]}"
  first=("${FAILED[@]}")
  if gate "${first[@]}"; then
    mapfile -t FAILED < <(failed_names)
    for name in "${first[@]}"; do
      [[ " ${FAILED[*]} " == *" $name "* ]] || AGAIN+=("$name")
    done
  else
    echo "check.sh: that did not come to its end, so the first result stands"
  fi
fi

# --- the end ------------------------------------------------------------------------------------------------------------

RESULT="$((PASSED + ${#AGAIN[@]} + ${#FAILED[@]})) checks ran, ${#FAILED[@]} failed"
[ ${#AGAIN[@]} = 0 ] || RESULT+=", ${#AGAIN[@]} failed first and passed alone"
[ $NAMELESS = 0 ] || RESULT+=", and the gate counts a failure that is no check's"
echo
echo "== check.sh: $RESULT =="
if [ ${#FAILED[@]} -gt 0 ] || [ $NAMELESS = 1 ]; then
  KEEP=1
  [ ${#FAILED[@]} = 0 ] || printf '  failed: %s\n' "${FAILED[@]}"
  echo "  why, is said above; the files are in $WORK, to be deleted by hand"
fi
[ ${#AGAIN[@]} = 0 ] || printf '  failed first and passed by itself: %s\n' "${AGAIN[@]}"
echo "$(wc -w <<< "${LEFT[*]}") were left out (./check.sh --list has their names):"
left_out
echo "$LEGEND"
echo "This clears nothing for a unit: that takes a whole release run with the owner's files, and an independent review (docs/SAFETY.md)."
[ ${#FAILED[@]} = 0 ] && [ $NAMELESS = 0 ]
