#!/usr/bin/env bash
# verify.sh — the release gate. It rebuilds and checks everything in this project from scratch: the no-brick gates
# (docs/SAFETY.md), the firmware images (the cleared ones must come out byte for byte as released), the player on this
# computer, as a 32-bit binary and as ARMv5 under qemu, and the boot scripts under the box's own BusyBox.
#
#   ./verify.sh STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT     the whole run
#   ./verify.sh --list [WORD ...]                          the checks by name, and what each needs
#   ./verify.sh --only NAME [--only NAME ...] [STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT]
#                                                          those checks alone, after what they need built first
#   --keep                                                 with either run: the work folder stays, whatever the result
# (the options stand before the inputs)
#   ./check.sh                                             every check that needs none of these inputs and no root: it asks --list which
#
# STOCK.gci is Gemini's cdmpnext_update_6.10.gci; the other three are the rekordbox export and one track's analysis.
# In the environment: MDJ_REAL=DIR (the real tracks: section 6), CK_BUSYBOX_ROOT=DIR (default: the stock rootfs unpacked
# here), MDJ_DEV=1 (a development run), MDJ_CLEAR=player (a run that may clear a player image). Toolchain: setup.sh.
#
# A check has a name (nudge.arm), a line on what it shows, and a command. Its full text, what it proves and what it does
# not see, is in docs/gate-checks.md under the same name. A check that fails names the step it ended at and shows what its
# programs said; the work folder then stays, with every file the run made: 6 GB in /tmp, copies of the owner's files among them.
# Delete it when you have seen what you need.
#
# At its end a whole run holds the checks that ran against --list: one that did not run, and that no line gives a reason for, is a
# failure. release/finish_release.sh looks for each by its name in the run's output.
#
# The exit code is the number of failures (98 stands for 98 or more).
#   99   a development run or a run with --only, without a failure, and --list: what clears nothing never exits 0.
#   75   with a last line "== refused ...": no check ran. The gate VM is busy with the CDJ emulator, its lock is another's,
#        the emulator's entry scripts are not patched to take it (DECISIONS Q165, below), or the call is wrong. A run with
#        75 failures ends "== done: 75 failure(s) ..." instead.
# A check that docs/SAFETY.md relies on may not be skipped: a missing prerequisite is a FAIL there. MDJ_DEV=1 turns those
# into skips. The only skips a release run allows are player checks (real tracks, artwork, fonts), and the last line says
# which images the run holds for. MDJ_CLEAR=player requires those too, so that exit code 0 alone clears a player image.
set -u
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

# the run's own settings, the caller's whatever they are: the C locale (under another one `ls`, `sort` and a range like
# [a-z] order letters differently), no sanitizer option, no Python caches in the tree
export LC_ALL=C
export PYTHONDONTWRITEBYTECODE=1
unset ASAN_OPTIONS UBSAN_OPTIONS TSAN_OPTIONS LSAN_OPTIONS MSAN_OPTIONS

# --- the call ---------------------------------------------------------------------------------------------------------

# no check ran: the reason on the last line
refuse() {
  echo "== refused: $*: no check ran =="
  exit 75
}

# The tests speak to each other over fixed ports on the loopback. So the run has a network of its own, with nothing in it but a
# loopback, where it may have one (root): another run on this machine does not meet it there. Without root it takes the
# machine's network, and two runs at once can fail each other
if [ -z "${OWN_NETWORK:-}" ] && unshare --net true 2> /dev/null; then
  export OWN_NETWORK=1
  exec unshare --net python3 -I -c '
import fcntl, os, signal, socket, struct, sys
SIOCSIFFLAGS, UP_RUNNING = 0x8914, 0x41
for s in signal.SIGPIPE, signal.SIGXFSZ: signal.signal(s, signal.SIG_DFL)      # (python ignores these two, and hands that on: a program that a closed connection ends on the unit would live on here)
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s: fcntl.ioctl(s, SIOCSIFFLAGS, struct.pack("16sh", b"lo", UP_RUNNING))
os.execv(sys.argv[1], sys.argv[1:])' "$BASH" "$ROOT/$(basename "$0")" "$@"
fi

ONLY=()                   # the checks asked for by name; none: every check runs
KEEP=0                    # 1: the work folder stays whatever the result
while [ $# -gt 0 ]; do
  case "$1" in
    --list)
      shift
      python3 -I -B tools/gate_checks.py --list "$@" || exit
      exit 99
      ;;
    --only)
      [ $# -gt 1 ] || refuse "--only takes the name of a check (./verify.sh --list)"
      ONLY+=("$2")
      shift 2
      ;;
    --keep)
      KEEP=1
      shift
      ;;
    -*)
      refuse "no option $1 (--list, --only NAME, --keep)"
      ;;
    *)
      break
      ;;
  esac
done
for word in "$@"; do
  case "$word" in
    -*) refuse "$word stands behind the inputs, where it would be overlooked: the options come first" ;;
  esac
done
[ $# -le 4 ] || refuse "$# inputs, and a run takes four (STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT)"

# --only: WANTED holds the checks asked for and those that build what they need
declare -A WANTED=()
if [ ${#ONLY[@]} -gt 0 ]; then
  names="$(python3 -I -B tools/gate_checks.py --with-needs "${ONLY[@]}")" || refuse "a name that --only gave is no check's"
  for name in $names; do WANTED[$name]=1; done
  echo "only ${ONLY[*]}; with what they need: ${#WANTED[@]} check(s)"
fi

# --- the gate VM's lock ----------------------------------------------------------------------------------------------

# DECISIONS Q165: the gate VM also hosts the CDJ emulator, never beside a gate run (the timed and RAM legs need the
# machine; tools/gatevm/README.md). Where the VM's lock is installed, this run holds it from here to its end, on
# descriptor 9: the one `vm-exclusive gate` hands down (VM_EXCLUSIVE_HELD=gate and the lock file on 9), else its own,
# refused while another holds it. The emulator's side takes the same lock. Then tools/vm_quiet_check.py refuses while
# the emulator or its build runs, or one of its entry scripts would start it without the lock (and checks the lock
# again, without taking it); §10 checks once more at the end. Exit 75: no leg ran.
VM_LOCK=/var/lib/mdj-vm/lock VM_WHO=/var/lib/mdj-vm/who
if [ -e "$VM_LOCK" ] && ! { [ "${VM_EXCLUSIVE_HELD:-}" = gate ] && [ /proc/self/fd/9 -ef "$VM_LOCK" ] && flock -n 9; }; then
  { exec 9<"$VM_LOCK" && flock -n 9; } 2>/dev/null || { echo "== refused (DECISIONS Q165): the gate VM's lock is held by another (last taken by: $(cat "$VM_WHO" 2>/dev/null)): no leg ran =="; exit 75; }
  export VM_EXCLUSIVE_HELD=gate; echo "gate: verify.sh in $ROOT (pid $$, since $(date -u +%FT%TZ))" 2>/dev/null > "$VM_WHO"
fi
python3 -I tools/vm_quiet_check.py; vmq=$?
if [ $vmq = 75 ]; then echo "== refused (DECISIONS Q165): the gate VM is busy, this run does not hold its lock, or the entry scripts of the CDJ emulator are not patched (tools/vm_quiet_check.py, above): no leg ran =="; exit 75
elif [ $vmq != 0 ]; then echo "== refused (DECISIONS Q165): tools/vm_quiet_check.py failed (exit $vmq, above): no leg ran =="; exit 75; fi

# --- the inputs and the work folder ----------------------------------------------------------------------------------

ORIG="$(readlink -f "${1:-}")"
PDB="$(readlink -f "${2:-}")"
EXT="$(readlink -f "${3:-}")"
DAT="$(readlink -f "${4:-}")"
W="$(mktemp -d "${TMPDIR:-/tmp}/gate.XXXXXXXX")" || refuse "no work folder can be made in ${TMPDIR:-/tmp}"

# the megabytes free where the work folder lies. On a full disk one check after the other fails, and none can write down why:
# so a run that has too little room refuses at once
room() { df -Pm "$W" | awk 'NR == 2 {print $4}'; }
ROOM_NEEDED=7000                                      # a whole run writes 6,300 (measured in parts for release A64)
[ ${#WANTED[@]} = 0 ] || ROOM_NEEDED=1000
if [ "$(room)" -lt $ROOM_NEEDED ]; then
  has="$(room)"
  rm -rf "$W"
  refuse "$has MB are free in ${TMPDIR:-/tmp}, and this run needs $ROOM_NEEDED (a failed run's folder there, gate.*, can go)"
fi

# what a program puts in "the temporary folder" goes into the work folder too, so that it leaves nothing outside it
mkdir "$W/tmp" "$W/checks"
export TMPDIR="$W/tmp"

# the run must leave the tree as it found it (the check tree.unchanged). logs/ is left out, since a run's own output may
# be written there, and so is .git, whose files change under a `git status`. release/manifest.sh makes the same list
tree_sums() {
  (
    cd "$ROOT" &&
    find . -path ./.git -prune -o -not -path './logs/*' -printf '%y %m %p -> %l\n' | LC_ALL=C sort &&
    find . -path ./.git -prune -o -type f -not -path './logs/*' -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
  )
}
tree_sums > "$W/tree.before"

# --- the compilers ---------------------------------------------------------------------------------------------------

ZIG="python3 -m ziglang cc"
# -fwrapv on every cross-build: both audio decoders (libmad, dr_flac) compute on signed ints that overflow by design on
# corrupt input (Addendum 41); -fwrapv makes that defined wrapping instead of UB. Harmless to correct code.
ARM="$ZIG -target arm-linux-musleabi -mcpu=arm926ej_s -Os -static -std=gnu11 -fwrapv"
# Addendum 55: the player, and every ARM build of its code that the tests run, links src/atomics_mt.c (__sync helpers that
# are atomic, on the kernel's __kuser_cmpxchg), and so does mdj_probe (Sander's decisions, 2026-11-13: on the unit its ring's
# acquire loads and release stores, the player's own, and its allocator run the player's helpers before the player does); src/atomics.c (non-atomic) stays for the on-box tools, whose threads share nothing through these helpers. The player also drops what nothing references (--gc-sections):
# with libmad's requantization table computed at start-up instead of compiled in, that keeps the images under their cap.
PLAYER_ARM="$ARM -ffunction-sections -fdata-sections -Wl,--gc-sections -fno-unwind-tables -fno-asynchronous-unwind-tables"
PLAYER_ARM_C="$ARM -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables"   # for a -c compile: zig cc would take -Wl,--gc-sections there as a
                                                          # relocatable link that keeps nothing (an object without main)
X32="$ZIG -target x86-linux-musl -O2 -std=gnu11 -fwrapv"
# the 10 libmad sources the player drives directly (no high-level decoder.c)
MAD="src/mp3/bit.c src/mp3/fixed.c src/mp3/frame.c src/mp3/huffman.c src/mp3/layer12.c src/mp3/layer3.c src/mp3/stream.c src/mp3/synth.c src/mp3/timer.c src/mp3/version.c"
MADO="bit fixed frame huffman layer12 layer3 stream synth timer version"

# --- the images' pins ------------------------------------------------------------------------------------------------

# the cleared images (docs/RELEASES.md): this tree must rebuild them byte for byte
V2_SHA=e4af1e2f3e9c4b9ff776ab44ee603316a81d496a2d30f41a01d777d81f9b4aaa
V3_SHA=f96eb97de93d5e0a8eac2865d7745af6474056c138dd75c5fd5e8ea9f045095d   # the add-on image (Addendum 50; rebuilt for release A65, Addendum 110)
STOCK_SHA=d0983e3f34da41b7f80fc0355935639f7144dc7366fe0973eec08c24844ab630

# --- the functions of a check (the selftests of this script and of tools/vm_quiet_check.py read this part, to its end) ---

fails=0
skips=0
RAN=()                    # the checks that ran, in order
TOOK=()                   # "SECONDS NAME" of each
CANNOT=()                 # why checks could not run here: what `need` and `pskip` said
HEADING=""                # a section's heading that is not printed yet
AT_ONCE=1                 # how many checks run side by side (side_by_side, below)
LOADAVG=/proc/loadavg     # how busy this machine is
UNTOLD=()                 # NAME TITLE of the checks that run side by side and are not told yet

pass() { echo "  PASS  $*"; }

fail() {
  echo "  FAIL  $*"
  fails=$((fails+1))
}

skip() {
  echo "  skip  $*"
  skips=$((skips+1))
}

# why checks could not run here is kept for the end, where each check must have run or be named by one of these lines. With --only
# nothing more is said now: one that was not asked for is no matter, and one that was is told at the end (then this returns 0)
cannot_here() {
  CANNOT+=("$1")
  [ ${#WANTED[@]} -gt 0 ]
}

# what SAFETY relies on cannot run here: a failure, a skip in a development run only
need() {
  cannot_here "$*" && return
  if [ "${MDJ_DEV:-0}" = 1 ]; then
    skip "$* (MDJ_DEV=1: not a release run)"
  else
    fail "$* — a release run needs this check (MDJ_DEV=1 allows the skip)"
  fi
}

# a player check cannot run here: a skip in an ordinary release run, which then clears only the instrumentation image, and
# a failure with MDJ_CLEAR=player
pskip() {
  cannot_here "$*" && return
  if [ "${MDJ_CLEAR:-}" = player ] && [ "${MDJ_DEV:-0}" != 1 ]; then
    fail "$* — MDJ_CLEAR=player: a player image needs this check"
  else
    skip "$*"
  fi
}

# whether the check NAME runs in this call
wanted() { [ ${#WANTED[@]} = 0 ] || [ -n "${WANTED[$1]:-}" ]; }

# whether the check NAME ran, for a line that shows what it left
ran() { [[ " ${RAN[*]} " == *" $1 "* ]]; }

# a section's heading; with --only it is printed when one of its checks runs
section() {
  HEADING="$1"
  [ ${#WANTED[@]} -gt 0 ] || say_heading
}
say_heading() {
  [ -z "$HEADING" ] || echo "== $HEADING =="
  HEADING=""
}

# microseconds since 1970
now_us() { echo "${EPOCHREALTIME/[.,]/}"; }

# one check: chk NAME "TITLE" "COMMAND"
chk() {
  wanted "$1" || return 0
  say_heading
  if [ "$AT_ONCE" -gt 1 ]; then
    while [ "$(jobs -pr | wc -l)" -ge "$AT_ONCE" ]; do wait -n; done
    run_check "$1" "$3" &
    UNTOLD+=("$1" "$2")
    return 0
  fi
  run_check "$1" "$3"
  tell_check "$1" "$2"
}

# runs a check's command in a shell of its own: an `exit` in it ends that check, never the run. In $W/checks/NAME/ stay
# began, whose time tells which files the check wrote; steps.txt, each step as the shell ran it, its values filled in;
# out.txt, what it printed; code; took, in microseconds; and load, how busy the machine was (not of those side by side, which make it)
run_check() {
  local here="$W/checks/$1" began
  mkdir -p "$here"
  : > "$here/began"
  began=$(now_us)
  (
    CHECK="$1"
    exec {steps}> "$here/steps.txt"
    BASH_XTRACEFD=$steps
    PS4='+ '
    set -x
    eval "$2"
  ) > "$here/out.txt" 2>&1
  echo $? > "$here/code"
  echo $(($(now_us) - began)) > "$here/took"
  [ "$AT_ONCE" -gt 1 ] || cut -d ' ' -f 1 "$LOADAVG" > "$here/load"
}

# tells a check's result: one line with its seconds, its measured figure if it gave one, and for a failure the reason
tell_check() {
  local here="$W/checks/$1" text="$1: $2" code took load
  RAN+=("$1")
  code=$(cat "$here/code" 2> /dev/null)
  if [ -z "$code" ]; then
    fail "$text: its result could not be written into $W, which has $(room) MB free"
    return
  fi
  took=$(cat "$here/took" 2> /dev/null)
  took="$((took / 1000000)).$((took / 100000 % 10))"
  TOOK+=("$took $1")
  [ ! -s "$here/figure" ] || text="$text: $(cat "$here/figure")"
  if [ "$code" = 0 ]; then
    pass "$text ($took s)"
  else
    fail "$text ($took s)"
    python3 -I -B "$ROOT/tools/gate_why.py" "$W" "$1" "$PDB" 2>&1 | sed 's/^/        /'
    load=$(cat "$here/load" 2> /dev/null)
    if [ "${load%%.*}" -ge "$(nproc)" ] 2> /dev/null; then
      echo "        this machine was busy: a load of $load on $(nproc) processor(s). A check about time itself can fail for that alone: ask it again by itself (--only $1)"
    fi
  fi
}

# what a program says into a pipe, kept in the check's folder for when it fails: PROGRAM | kept | grep -q WORDS
# (tee runs by itself: the pipe ends when its reader has what it wants, also where the program left a child behind that holds
# its output open. A pipe's verdict is its reader's: a program that says the words and then crashes passes. So a new check writes
# PROGRAM > FILE && grep ... FILE)
kept() { tee "$W/checks/$CHECK/said.$EPOCHREALTIME" <&0 & }

# a measured check says its figure: it stands behind the title, in the PASS and in the FAIL line
figure() { echo "$*" > "$W/checks/$CHECK/figure"; }

# says FILE LINE: a checker's last line is this one, word for word. The sizes of its lists of exceptions and the number of its
# planted mistakes stand in it, so that no list grows and no selftest shrinks without a change in this script; and in the log,
# as the check's figure
says() {
  local last
  last="$(tail -1 "$1")"
  if [ "$last" != "$2" ]; then
    echo "it ends with:  $last"
    echo "pinned here:   $2"
    return 1
  fi
  figure "${2#*: }"
}

# the checks from here to one_by_one run side by side, as many at once as there are processors, and memory for them
# (MB: what the largest takes); they are told in their order
side_by_side() {
  local mb="$1" free
  free=$(sed -n 's/^MemAvailable: *\([0-9]*\) kB$/\1/p' /proc/meminfo)
  AT_ONCE=$((${free:-0} / 1024 / mb))
  [ "$AT_ONCE" -le "$(nproc)" ] || AT_ONCE=$(nproc)
}
one_by_one() {
  local i
  wait
  AT_ONCE=1
  for ((i = 0; i < ${#UNTOLD[@]}; i += 2)); do tell_check "${UNTOLD[i]}" "${UNTOLD[i+1]}"; done
  UNTOLD=()
}

# --- what several checks use ----------------------------------------------------------------------------------------

# words N: the N facts that player/tests/testdata/source_words.txt has under this check's name hold in the player's source, asked word
# by word: its layout and its notes are nothing to them
words() {
  if ! python3 -I -B "$ROOT/player/tests/source_words.py" "$CHECK" > "$W/checks/$CHECK/words" 2>&1; then
    cat "$W/checks/$CHECK/words"
    return 1
  fi
  says "$W/checks/$CHECK/words" "SOURCE WORDS RIGHT: $1 fact(s)"
}

# a Python script that may write no file and start no program: it ends with 97 where it tries
nowrite() {
  python3 -I -B -c 'import os,runpy,sys; W=os.O_WRONLY|os.O_RDWR|os.O_CREAT|os.O_TRUNC|os.O_APPEND; sys.addaudithook(lambda e,a: (os.write(2,("nowrite: it opens a file to write, or starts a program: %s %s\n"%(e,a[0])).encode()),os._exit(97)) if (e=="open" and isinstance(a[2],int) and a[2]&W) or e in ("subprocess.Popen","os.system","os.exec","os.fork","os.forkpty","os.posix_spawn") else None); sys.argv=sys.argv[1:]; runpy.run_path(sys.argv[0],run_name="__main__")' "$@"
}

# every file of the player is on player/README.md, in the words that it has for itself (player/gen/mkreadme.py writes that list)
docs_player_files() {
  (cd player && python3 -I -B gen/mkreadme.py --check)
}

# every firmware/ and tools/ script has its row in README.md
docs_tools() {
  local f missing=""
  for f in $(ls firmware/*.py firmware/*.sh tools/*.py 2>/dev/null); do
    grep -q "$(basename "$f")" README.md || missing="$missing $f"
  done
  [ -z "$missing" ] || { echo "not in README.md:$missing"; return 1; }
}

# whether this tree is the public copy, by the marks of release/check_pins.py: what that copy leaves out is not here, and what it alone
# has at its top is
public_copy() {
  local left_out
  for left_out in STATUS.md HANDOVER.md docs/DECISIONS.md maint; do
    [ ! -e "$ROOT/$left_out" ] || return 1
  done
  [ -f "$ROOT/THIRD-PARTY.md" ]
}

# no file, folder or link was added, changed or removed since the run began
tree_unchanged() {
  tree_sums > "$W/tree.after"
  cmp -s "$W/tree.before" "$W/tree.after" && return 0
  echo "the run changed the tree:"
  diff "$W/tree.before" "$W/tree.after" | grep '^[<>]' | head -10
  return 1
}

# --- the measured checks: exact ARMv5 instructions under qemu-arm ----------------------------------------------------

# (cpu_bench and brbench built with symbols: the checks cost.build and cost.library_build. FINDINGS Addendum 29)

# the instructions of one run of a bench, its start included: count BENCH ARGUMENTS
count() { bash bench/armcount.sh "$W/$1.armv5" "${@:2}" | head -1 | awk '{print $4}'; }

# whether each argument is a count, digits alone: a bench that did not run gives none, and that is a failure
are_counts() {
  local n
  for n in "$@"; do
    case "$n" in
      ''|*[!0-9]*)
        echo "no count: '$n'"
        return 1
        ;;
    esac
  done
}

# the 256-frame audio periods of one run of cpu_bench, split at cpu_bench_mark() in the emulator's log (bench/periodmax.c):
# prints "PERIODS LARGEST MEAN", the last two in instructions, and nothing when it could not count them
periods() {
  local mark
  mark=$(nm "$W/cpu_bench_sym.armv5" | awk '$3 == "cpu_bench_mark" {print $1}')
  [ -n "$mark" ] || return 1
  qemu-arm-static -d exec,nochain,in_asm -D /dev/fd/3 "$W/cpu_bench_sym.armv5" "$@" 3>&1 > /dev/null 2> /dev/null |
    "$W/periodmax" "$mark" |
    sed -n 's/^periods \([0-9]*\), largest \([0-9]*\) instructions (period [0-9]*), mean \([0-9]*\)$/\1 \2 \3/p'
}

# the deck as the player renders it, through a window made by hand: deck_periods PERIODS ARGUMENTS OF keylock_deck. It sets
# LARGEST, the largest period, MEAN, and SECOND, the instructions a second; a run without PERIODS periods fails
deck_periods() {
  local n
  read -r n LARGEST MEAN <<< "$(periods keylock_deck "${@:2}")"
  are_counts "$n" "$LARGEST" "$MEAN" || return 1
  [ "$n" = "$1" ] || return 1
  SECOND=$((MEAN * 44100 / 256))
}

cost_no_soft_float() {
  $ZIG -target arm-linux-musleabi -mcpu=arm926ej_s -Os -std=gnu11 -Isrc -c -o "$W/audit.o" tests/arm_audit.c || return 1
  python3 - "$W/audit.o" <<'PY' > "$W/soft_float.txt" || return 1
import sys, lief
b = lief.parse(sys.argv[1])
und = sorted({s.name for s in b.symbols if s.shndx == 0 and s.name.startswith("__aeabi")})
fl = [s for s in und if s.startswith(("__aeabi_d", "__aeabi_f", "__aeabi_i2", "__aeabi_ui2", "__aeabi_l2", "__aeabi_ul2"))]
print("helpers needed by the headers (tests/arm_audit.c):", ", ".join(und) if und else "none")
sys.exit(1 if fl else 0)
PY
  figure "$(cat "$W/soft_float.txt")"
}

cost_deck_frame() {
  local none ten frame
  none=$(count cpu_bench_sym ui "$EXT" "$DAT" "$PDB" 0)
  ten=$(count cpu_bench_sym ui "$EXT" "$DAT" "$PDB" 10)
  are_counts "$none" "$ten" || return 1
  frame=$(((ten - none) / 10))
  echo "$frame" > "$W/cost_deck_frame.txt"
  figure "$frame ARM instructions a frame"
  [ "$frame" -gt 0 ] && [ "$frame" -le 1000000 ]
}

cost_panel_copy() {
  local none ten deck copy
  none=$(FLIP=1 count cpu_bench_sym ui "$EXT" "$DAT" "$PDB" 0)
  ten=$(FLIP=1 count cpu_bench_sym ui "$EXT" "$DAT" "$PDB" 10)
  deck=$(cat "$W/cost_deck_frame.txt")
  are_counts "$none" "$ten" "$deck" || return 1
  copy=$(((ten - none) / 10 - deck))
  figure "$copy ARM instructions a frame"
  [ "$copy" -gt 0 ] && [ "$copy" -le 600000 ]
}

cost_master_tempo() {
  local none one second
  none=$(count cpu_bench_sym keylock 0)
  one=$(count cpu_bench_sym keylock 1)
  are_counts "$none" "$one" || return 1
  second=$((one - none))
  echo "$second" > "$W/cost_master_tempo.txt"
  figure "$second ARM instructions a second of audio"
  [ "$second" -gt 0 ] && [ "$second" -le 60000000 ]
}

cost_master_tempo_192k() {
  local none one plain second
  none=$(count cpu_bench_sym keylock 0 192000)
  one=$(count cpu_bench_sym keylock 1 192000)
  plain=$(cat "$W/cost_master_tempo.txt")
  are_counts "$none" "$one" "$plain" || return 1
  second=$((one - none))
  figure "$second ARM instructions a second, $plain at 44.1 kHz"
  [ "$second" -ge $((plain * 95 / 100)) ] && [ "$second" -le $((plain * 105 / 100)) ]
}

# the last run, the library's own order with the whole search in one period, shows that the measure sees an unspread search
cost_tempo_periods() {
  local tempo n largest mean found="" whole
  for tempo in 66847 69468 61604; do                         # +2, +6 and -6 %
    read -r n largest mean <<< "$(periods keylock_periods $tempo 2)"
    are_counts "$n" "$largest" || return 1
    found="$found $largest"
    [ "$n" = 344 ] && [ "$largest" -gt 0 ] && [ "$largest" -le 1000000 ] || return 1
  done
  read -r n whole mean <<< "$(periods keylock_periods 69468 2 0)"
  are_counts "$whole" || return 1
  figure "$found ARM instructions, $whole in the library's order"
  [ "$whole" -gt 2000000 ]
}

cost_mp3() {
  local none two second
  none=$(count cpu_bench_sym decode tests/testdata/synth_caseD_lame.mp3 0)
  two=$(count cpu_bench_sym decode tests/testdata/synth_caseD_lame.mp3 2)
  are_counts "$none" "$two" || return 1
  second=$(((two - none) / 2))
  figure "$second ARM instructions a second of audio"
  [ "$second" -gt 0 ] && [ "$second" -le 30000000 ]
}

cost_flac() {
  local none two second
  none=$(count cpu_bench_sym decode tests/testdata/synth_src.flac 0)
  two=$(count cpu_bench_sym decode tests/testdata/synth_src.flac 2)
  are_counts "$none" "$two" || return 1
  second=$(((two - none) / 2))
  figure "$second ARM instructions a second of audio"
  [ "$second" -gt 0 ] && [ "$second" -le 15000000 ]
}

cost_flac_192k() {
  local none one second
  ffmpeg -v error -y -i tests/testdata/synth_src.wav \
    -af "aresample=192000,aformat=sample_fmts=dbl,aeval=val(0)+0.00003*(2*random(0)-1)|val(1)+0.00003*(2*random(1)-1):c=same" \
    -c:a flac -compression_level 8 -sample_fmt s32 -bits_per_raw_sample 24 "$W/f192.flac" || return 1
  none=$(count cpu_bench_sym decode "$W/f192.flac" 0)
  one=$(count cpu_bench_sym decode "$W/f192.flac" 1)
  are_counts "$none" "$one" || return 1
  second=$((one - none))
  figure "$second ARM instructions a second of audio"
  [ "$second" -gt 0 ] && [ "$second" -le 60000000 ]
}

# keylock_deck TEMPO MASTER_TEMPO SECONDS EVENT: event 0 plays on, 1 is a hot cue every second, 2 a jump into a cue's
# pre-roll and back, 3 a pause, 4 the clock at 1.0 from a fraction of a frame, the control that costs the per-frame path
cost_tempo_window() {
  local at6 at6_most at2 at2_most hot_most roll_most paused paused_plain control control_most
  deck_periods 172 6 1 1 0 || return 1
  at6=$SECOND at6_most=$LARGEST
  deck_periods 172 2 1 1 0 || return 1
  at2=$SECOND at2_most=$LARGEST
  deck_periods 344 6 1 2 1 || return 1
  hot_most=$LARGEST
  deck_periods 344 6 1 2 2 || return 1
  roll_most=$LARGEST
  deck_periods 172 6 1 1 3 || return 1
  paused=$SECOND
  deck_periods 172 6 0 1 3 || return 1
  paused_plain=$SECOND
  deck_periods 172 6 1 1 4 || return 1
  control=$SECOND control_most=$LARGEST
  figure "at +6 % $at6 and at +2 % $at2 ARM instructions a second, the largest period $at6_most and $at2_most;" \
    "hot cues $hot_most, the pre-roll $roll_most; paused $paused a second, $paused_plain without the keylock;" \
    "the control $control a second, its largest period $control_most"
  [ "$at6" -le 45000000 ] && [ "$at2" -le 45000000 ] &&
    [ "$at6_most" -le 500000 ] && [ "$at2_most" -le 500000 ] &&
    [ "$hot_most" -le 500000 ] && [ "$roll_most" -le 500000 ] &&
    [ "$paused" -le 1000000 ] && [ "$paused" -le $((2 * paused_plain)) ] &&
    [ "$control" -ge 50000000 ] && [ "$control_most" -ge 1000000 ]
}

# event 7: the deck paused in CDJ mode after 1 s of play, its 13 CD frames over and over; event 0: playing on
cost_pause() {
  local plays paused paused_most mt_plays mt_paused mt_paused_most
  deck_periods 172 6 0 1 0 || return 1
  plays=$SECOND
  deck_periods 172 6 0 1 7 || return 1
  paused=$SECOND paused_most=$LARGEST
  deck_periods 172 6 1 1 0 || return 1
  mt_plays=$SECOND
  deck_periods 172 6 1 1 7 || return 1
  mt_paused=$SECOND mt_paused_most=$LARGEST
  figure "paused $paused ARM instructions a second, playing $plays; with MASTER TEMPO $mt_paused and $mt_plays;" \
    "the largest period $paused_most and $mt_paused_most"
  [ "$paused" -le $((plays * 105 / 100)) ] && [ "$mt_paused" -le $((mt_plays * 105 / 100)) ] &&
    [ "$mt_paused_most" -le 500000 ] && [ "$paused_most" -le 200000 ] &&
    [ "$paused" -ge $((plays / 2)) ]
}

# event 8: a 0.1 s loop repeating with the dip; event 9: the same loop, 4,000 frames long, too short for a dip. At least 300
# instructions a period more: the measure sees the dip
cost_loop_dip() {
  local dip dip_most hard hard_most mt_dip mt_dip_most mt_hard mt_hard_most
  deck_periods 172 6 0 1 8 || return 1
  dip=$MEAN dip_most=$LARGEST
  deck_periods 172 6 0 1 9 || return 1
  hard=$MEAN hard_most=$LARGEST
  deck_periods 172 6 1 1 8 || return 1
  mt_dip=$MEAN mt_dip_most=$LARGEST
  deck_periods 172 6 1 1 9 || return 1
  mt_hard=$MEAN mt_hard_most=$LARGEST
  figure "a period on average $dip ARM instructions with the dip, $hard without; with MASTER TEMPO $mt_dip and $mt_hard;" \
    "the largest $dip_most and $mt_dip_most, $hard_most and $mt_hard_most"
  [ "$dip" -ge $((hard + 300)) ] && [ "$dip" -le $((hard * 102 / 100)) ] &&
    [ "$mt_dip" -le $((mt_hard * 102 / 100)) ] &&
    [ "$dip_most" -le $((hard_most + 20000)) ] && [ "$mt_dip_most" -le $((mt_hard_most + 20000)) ]
}

# event 10: a 4,000-frame loop set every 0.4 s around the playhead and halved with its end 1,000 frames behind it, which
# makes the deck jump; event 11: its end 1,000 frames ahead, no jump. At tempo 0 the jump's cost stands out; at least 2,000
# instructions more: the measure sees the jump
cost_halving() {
  local jump_most control_most
  deck_periods 172 0 0 1 10 || return 1
  jump_most=$LARGEST
  deck_periods 172 0 0 1 11 || return 1
  control_most=$LARGEST
  figure "the largest period $jump_most ARM instructions with the jump, $control_most without"
  [ "$jump_most" -ge $((control_most + 2000)) ] && [ "$jump_most" -le $((control_most + 20000)) ]
}

# event 12: event 10 with QUANTIZE on and a 120 BPM grid, so that the jump lands in phase; the bench's own count says that
# its two jumps were armed to (event 12) and that event 10's were not
cost_halving_in_phase() {
  local plain_most control_most phase_most
  deck_periods 172 0 0 1 10 || return 1
  plain_most=$LARGEST
  deck_periods 172 0 0 1 11 || return 1
  control_most=$LARGEST
  deck_periods 172 0 0 1 12 || return 1
  phase_most=$LARGEST
  figure "the largest period $phase_most ARM instructions landing in phase, $plain_most not in phase, $control_most without a jump"
  [ "$(halvings_say 10 'keylock_deck: 2 halvings, 0 of them jumps landing in phase')" = 1 ] &&
    [ "$(halvings_say 12 'keylock_deck: 2 halvings, 2 of them jumps landing in phase')" = 1 ] &&
    [ "$phase_most" -ge $((control_most + 2000)) ] && [ "$phase_most" -le $((control_most + 20000)) ] &&
    [ "$phase_most" -le $((plain_most + 1000)) ]
}
halvings_say() { qemu-arm-static "$W/cpu_bench_sym.armv5" keylock_deck 0 0 1 "$1" 2> /dev/null | grep -cx "$2"; }

# brbench's own line, read outside the counter, which drops it and the exit code: a bench that did nothing fails
brbench_says() { qemu-arm-static "$W/brbench_sym.armv5" "${@:2}" 2>&1 | grep -qE "^brbench: $1\$"; }

cost_library_sort() {
  local load both sort
  load=$(count brbench_sym load "$W/big4000.pdb")
  both=$(count brbench_sym sort "$W/big4000.pdb")
  are_counts "$load" "$both" || return 1
  sort=$((both - load))
  figure "$sort ARM instructions"
  [ "$sort" -ge 5000000 ] && [ "$sort" -le 30000000 ] &&
    brbench_says 'sort: 4000 tracks by title' sort "$W/big4000.pdb"
}

cost_library_load() {
  local many one load
  many=$(count brbench_sym load "$W/bignames.pdb")
  one=$(count brbench_sym load "$W/big1.pdb")
  are_counts "$many" "$one" || return 1
  load=$((many - one))
  figure "$load ARM instructions"
  [ "$load" -ge 20000000 ] && [ "$load" -le 70000000 ] &&
    brbench_says 'load: 4000 tracks, .*' load "$W/bignames.pdb" &&
    brbench_says 'load: 1 tracks, .*' load "$W/big1.pdb"
}

cost_playlist_frame() {
  local none ten frame
  none=$(count brbench_sym frames "$W/bigpl.pdb" 1 0)
  ten=$(count brbench_sym frames "$W/bigpl.pdb" 1 10)
  are_counts "$none" "$ten" || return 1
  frame=$(((ten - none) / 10))
  figure "$frame ARM instructions a frame"
  [ "$frame" -ge 100000 ] && [ "$frame" -le 1000000 ] &&
    brbench_says '10 frames of the browser \(the playlists\), 4000 tracks, 256 playlists, .*' frames "$W/bigpl.pdb" 1 10
}

cost_browser_frame() {
  local none ten frame
  none=$(count brbench_sym frames "$W/big4000.pdb" 0 0)
  ten=$(count brbench_sym frames "$W/big4000.pdb" 0 10)
  are_counts "$none" "$ten" || return 1
  frame=$(((ten - none) / 10))
  figure "$frame ARM instructions a frame"
  [ "$frame" -ge 100000 ] && [ "$frame" -le 700000 ] &&
    brbench_says '10 frames of the browser \(the tracks\), 4000 tracks, .*' frames "$W/big4000.pdb" 0 10
}

# --- the checks -----------------------------------------------------------------------------------------------------

section "0. toolchain and inputs"
[ ${#WANTED[@]} -gt 0 ] || echo "        the locale is C, whatever the caller's; every file goes into $W"

# a wrong input ends the run at once: every later check builds on them, and some run the stock file's rc.local as root
stop_here() {
  echo "== stopped: $*: stopping here =="
  [ $KEEP = 1 ] || rm -rf "$W"
  exit 1
}
chk stock.image "the stock image is Gemini's 6.10 file (sha256 d0983e3f...)" \
  "[ \"\$(sha256sum '$ORIG' | cut -c1-64)\" = $STOCK_SHA ]"
[ $fails = 0 ] || stop_here "$ORIG is not Gemini's stock 6.10 file"
chk stock.export "the export and the track's two analysis files are there" \
  "[ -f '$PDB' ] && [ -f '$EXT' ] && [ -f '$DAT' ]"
[ $fails = 0 ] || stop_here "EXPORT.pdb, ANLZ.EXT or ANLZ.DAT is missing"
# the lock's own checks come after the stock file's: should the check let the run of verify.sh that vm_check.refuses makes
# through, that run stops there (its inputs are none) instead of running this check again
if [ "$(id -u)" = 0 ]; then
  vmq_want="vm_quiet_check selftest: 254 cases right"
  vmx_want="test_gatevm: 76 cases right"
else
  vmq_want="vm_quiet_check selftest: 253 cases right (not root: no process of another user can be planted)"
  vmx_want="test_gatevm: 70 cases right (not root: install.sh and another user's run not tested)"
fi
chk vm_check.self "the gate VM's check (tools/vm_quiet_check.py) is right in every one of its cases" \
  "TMPDIR=/tmp python3 -I tools/vm_quiet_check.py --selftest > '$W/vmq.txt' 2>&1;
   r=\$?;
   cat '$W/vmq.txt';
   [ \$r = 0 ] &&
   [ \"\$(cat '$W/vmq.txt')\" = \"\$vmq_want\" ]"
chk vm_check.refuses "verify.sh refuses before any check while a lock it must test is held" \
  "exec 7>'$W/vmq_extra.lock' &&
   flock -n 7 &&
   {
     MDJ_VM_EXTRA_LOCK='$W/vmq_extra.lock' bash ./verify.sh none none none none > '$W/vmq_run.txt' 2>&1;
     r=\$?;
     cat '$W/vmq_run.txt';
     [ \$r = 75 ] &&
     [ \"\$(tail -n 1 '$W/vmq_run.txt')\" = '== refused (DECISIONS Q165): the gate VM is busy, this run does not hold its lock, or the entry scripts of the CDJ emulator are not patched (tools/vm_quiet_check.py, above): no leg ran ==' ] &&
     grep -q 'the extra lock .* (MDJ_VM_EXTRA_LOCK) is held by another' '$W/vmq_run.txt' &&
     ! grep -q '^== [0-9]' '$W/vmq_run.txt';
   }"
chk gate.self "a check that fails says why, one runs by itself, and no way of running clears more than a whole run" \
  "python3 -I -B tools/test_gate.py '$W/gate_self' > '$W/gate_self.txt' 2>&1 &&
   says '$W/gate_self.txt' 'GATE TESTS PASSED: 176 cases'"
chk gate.names "every check has a name and a text of its own, none can be left out without a word, and nothing calls one by a line number" \
  "python3 -I -B tools/gate_checks.py --check > '$W/gate_names.txt' 2>&1 &&
   says '$W/gate_names.txt' 'GATE NAMES RIGHT: 3 checks may be left out without a word, 2 line numbers stay'"
chk tests.all_run "every file of player/tests is run by something the gate runs, and so is every test elsewhere" \
  "python3 -I -B tools/gate_checks.py --tests > '$W/gate_tests.txt' 2>&1 &&
   says '$W/gate_tests.txt' 'TESTS ALL RUN: 6 files are for hand work'"
chk gate_vm.tools "the gate VM's lock tools do what they should (tools/gatevm/test_gatevm.py)" \
  "TMPDIR=/tmp python3 -I tools/gatevm/test_gatevm.py > '$W/vmx.txt' 2>&1;
   r=\$?;
   cat '$W/vmx.txt';
   [ \$r = 0 ] &&
   [ \"\$(cat '$W/vmx.txt')\" = \"\$vmx_want\" ]"
chk gate_vm.installed "where the gate VM's lock is installed, its copies of the check and of vm-exclusive are this tree's" \
  "[ ! -e /usr/local/lib/mdj-vm ] ||
   {
     cmp /usr/local/lib/mdj-vm/vm_quiet_check.py tools/vm_quiet_check.py &&
     cmp /usr/local/bin/vm-exclusive tools/gatevm/vm-exclusive.sh;
   }"
chk tools.zig "zig 0.17.0 (clang 22.1.8), the compiler the released ARM binaries came from" \
  "[ \"\$(python3 -m ziglang version)\" = 0.17.0 ]"
chk stock.unpack "the stock rootfs unpacks with the kernel's own code" \
  "bash firmware/extract_rootfs.sh '$ORIG' '$W/stockroot'"
BBROOT="${CK_BUSYBOX_ROOT:-$W/stockroot}"
if [ -n "${CK_BUSYBOX_ROOT:-}" ] && [ "${MDJ_DEV:-0}" != 1 ]; then
  chk stock.busybox "CK_BUSYBOX_ROOT holds the stock image's own BusyBox, kobs-ng and libraries" \
    "cmp '$CK_BUSYBOX_ROOT/bin/busybox' '$W/stockroot/bin/busybox' &&
     cmp '$CK_BUSYBOX_ROOT/usr/bin/kobs-ng' '$W/stockroot/usr/bin/kobs-ng' &&
     diff -r '$CK_BUSYBOX_ROOT/lib' '$W/stockroot/lib' >/dev/null"
fi
chk tools.qemu "qemu-arm-static is here" \
  "command -v qemu-arm-static"

section "1. no-brick gates (docs/SAFETY.md)"
chk brick.audit "the brick audit: nothing that runs on the unit reaches NAND, the fuses, the ROM's bits, a reboot or a screen blank" \
  "python3 -I firmware/brick_audit.py > '$W/ba.txt' 2>&1 &&
   grep -q '^brick audit: .*: BRICK AUDIT PASSED\$' '$W/ba.txt'"
chk brick.self "the brick audit catches each of its 209 planted violations by the rule it breaks" \
  "python3 -I firmware/brick_audit.py --selftest > '$W/ba_self.txt' 2>&1 &&
   grep -q '^BRICK AUDIT SELFTEST PASSED (209 plants, 6 harmless lines)\$' '$W/ba_self.txt'"
chk brick.reach "the brick audit reads all the C that goes into the unit's five programs" \
  "python3 -I firmware/audit_reach.py > '$W/reach.txt' &&
   says '$W/reach.txt' 'AUDIT REACH RIGHT: the brick audit reads all the C of the unit'\''s 5 programs, but for 4 tables of numbers of libmad'\''s'"
chk brick.reach_self "a file that a program takes in and the brick audit does not read is told by its name" \
  "python3 -I firmware/audit_reach.py --selftest '$W/reach' > '$W/reach_self.txt' &&
   says '$W/reach_self.txt' 'AUDIT REACH SELFTEST PASSED: 7 of 7'"
chk brick.flash_tools "the brick audit's list covers every flash, NAND and UBI tool of the stock rootfs" \
  "python3 -I firmware/brick_audit.py --stockroot '$W/stockroot' > '$W/ba_root.txt' 2>&1 &&
   grep -q '^stock rootfs: .*, STOCKROOT CHECK PASSED: all on R2.s list\$' '$W/ba_root.txt'"
chk logger.rules "the logger's rc.local passes its static rules" \
  "cat '$W/stockroot/etc/rc.d/rc.local' firmware/instrument/mdj_logger.sh > '$W/rc.local.instr' &&
   python3 -I firmware/instrument/static_rules.py '$W/rc.local.instr' '$W/stockroot/etc/rc.d/rc.local'"

chk logger.rules_self "the logger's static rules catch each of 37 planted mutations" \
  "python3 -I firmware/instrument/static_rules.py --selftest '$W/rc.local.instr' '$W/stockroot/etc/rc.d/rc.local' | kept | grep -q 'STATIC RULES SELFTEST PASSED (37 mutations)'"

chk addon.rules "the add-on's rc.local passes its static rules" \
  "cat '$W/stockroot/etc/rc.d/rc.local' firmware/addon/mdj_addon.sh > '$W/rc.local.addon' &&
   python3 -I firmware/addon/static_rules_addon.py '$W/rc.local.addon' '$W/stockroot/etc/rc.d/rc.local'"
chk addon.rules_self "the add-on's static rules catch each of 13 planted mutations" \
  "python3 -I firmware/addon/static_rules_addon.py --selftest '$W/rc.local.addon' '$W/stockroot/etc/rc.d/rc.local' | kept | grep -q 'STATIC RULES (ADD-ON) SELFTEST PASSED (13 mutations)'"

section "2. ARMv5 cross-builds (musl static; deterministic)"
cd player
mkdir -p "$W/arm"
chk onbox.build "the five binaries that go into images build" \
  "$PLAYER_ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/mdj_player.armv5' src/mdj_player.c $MAD src/atomics_mt.c -lpthread &&
   $ARM -o '$W/arm/mdj_probe.armv5' onbox/mdj_probe.c src/atomics_mt.c -lm &&
   $ARM -o '$W/arm/mdj_netd.armv5' onbox/mdj_netd.c src/atomics.c -lm &&
   $ARM -Isrc -o '$W/arm/mdj_input_test.armv5' onbox/mdj_input_test.c src/atomics.c -lm &&
   $ARM -Isrc -o '$W/arm/mdj_output_test.armv5' onbox/mdj_output_test.c src/atomics.c -lm"
chk onbox.static "each of the five is a static ARM EABI binary" \
  "for t in mdj_player mdj_probe mdj_netd mdj_input_test mdj_output_test; do
     file '$W/arm/'\$t.armv5 | grep -q 'ARM.*statically linked' ||
     exit 1;
   done"
chk onbox.again "a second build of each of the five is byte-identical" \
  "$PLAYER_ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/mdj_player.again' src/mdj_player.c $MAD src/atomics_mt.c -lpthread &&
   cmp '$W/arm/mdj_player.armv5' '$W/arm/mdj_player.again' &&
   $ARM -o '$W/arm/mdj_probe.again' onbox/mdj_probe.c src/atomics_mt.c -lm &&
   cmp '$W/arm/mdj_probe.armv5' '$W/arm/mdj_probe.again' &&
   $ARM -o '$W/arm/mdj_netd.again' onbox/mdj_netd.c src/atomics.c -lm &&
   cmp '$W/arm/mdj_netd.armv5' '$W/arm/mdj_netd.again' &&
   $ARM -Isrc -o '$W/arm/mdj_input_test.again' onbox/mdj_input_test.c src/atomics.c -lm &&
   cmp '$W/arm/mdj_input_test.armv5' '$W/arm/mdj_input_test.again' &&
   $ARM -Isrc -o '$W/arm/mdj_output_test.again' onbox/mdj_output_test.c src/atomics.c -lm &&
   cmp '$W/arm/mdj_output_test.armv5' '$W/arm/mdj_output_test.again'"
for t in deck_test keylock_test ui_test cues_test jog_test resample_test sinc_table_test bigfont_test art_test \
         mysetting_test ledproto_test hatch_test stick_test scratch_test sync_test link_test prolink_test plnet_test \
         lib_test outclock_test atomics_test audio_safety_test display_safety_test ladder_test; do
  chk "${t%_test}.build_arm" "tests/$t.c builds as a static ARM EABI binary" \
    "$ARM -Isrc -o '$W/arm/$t.armv5' tests/$t.c src/atomics_mt.c -lm &&
     file '$W/arm/$t.armv5' | grep -q 'ARM.*statically linked'"
done
chk stream.build_arm "tests/stream_test.c builds for ARM (libmad FPM_ARM)" \
  "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/stream_test.armv5' tests/stream_test.c $MAD src/atomics_mt.c"
chk rq_table.build_arm "tests/rq_table_test.c builds for ARM" \
  "$ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/rq_table_test.armv5' tests/rq_table_test.c src/mp3/bit.c src/mp3/fixed.c src/mp3/huffman.c src/atomics_mt.c"
chk crc_table.build_arm "tests/crc_table_test.c builds for ARM" \
  "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/crc_table_test.armv5' tests/crc_table_test.c src/atomics_mt.c"
cd "$ROOT"

section "3. firmware images (firmware/)"
chk sb.self "the SB v2 packer: stock unpacked and packed again is byte-identical, a bad stream is refused" \
  "python3 -I firmware/sbv2_pack.py '$ORIG' --selftest"
chk image.tooling "the image tooling fails closed" \
  "python3 -I firmware/test_firmware.py '$ORIG' | kept | grep -qxF 'FIRMWARE TOOLING TESTS PASSED (40 checks)'"
# each of these packs a whole image: about a minute of one processor and 512 MB
side_by_side 700
chk image.v2 "the instrumentation image builds from this tree" \
  "python3 -I firmware/build_instrument_fw.py '$ORIG' -o '$W/instr.gci' --probe '$W/arm/mdj_probe.armv5' > '$W/instr.log' 2>&1 &&
   grep -q 'RESULT: ALL OK' '$W/instr.log'"
chk image.player_test "the player TEST image builds and verifies" \
  "python3 -I firmware/build_player_fw.py '$ORIG' -o '$W/player_test.gci' --test-only --player '$W/arm/mdj_player.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' --netd '$W/arm/mdj_netd.armv5' > '$W/player.log' 2>&1 &&
   grep -q 'RESULT: OK' '$W/player.log'"
chk image.addon "the ADD-ON image builds from this tree" \
  "python3 -I firmware/build_addon_fw.py '$ORIG' -o '$W/addon.gci' --player '$W/arm/mdj_player.armv5' --netd '$W/arm/mdj_netd.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' > '$W/addon.log' 2>&1 &&
   grep -q 'RESULT: ALL OK' '$W/addon.log'"
one_by_one
# (the report's checker takes longest and needs only the first image, so it starts beside the packings)
side_by_side 700
chk report.check "the report checker answers the on-unit gate's items right on synthetic v2 reports" \
  "python3 -I tools/test_report_check.py '$ORIG' '$W/instr.gci' | kept | grep -qxF 'REPORT CHECK TESTS PASSED (123 checks)'"
chk image.player_packing "the player TEST image is packed as the add-on is" \
  "{
     python3 -I firmware/packing_check.py '$W/player_test.gci' > '$W/packing.txt' 2>&1;
     pc=\$?;
     tail -4 '$W/packing.txt';
     [ \$pc = 0 ] &&
     grep -qxF 'PACKED AS THE ADD-ON' '$W/packing.txt';
   }"
chk image.v2_packing "the instrumentation image, packed otherwise, is told from it" \
  "{
     python3 -I firmware/packing_check.py '$W/instr.gci' > '$W/packing_v2.txt' 2>&1;
     pc=\$?;
     tail -4 '$W/packing_v2.txt';
     [ \$pc = 1 ] &&
     grep -qxF 'NOT PACKED AS THE ADD-ON' '$W/packing_v2.txt';
   }"
one_by_one
chk image.v2_pinned "... and is BYTE-IDENTICAL to the released mdj_instrument_v2.gci (sha256 e4af1e2f..., docs/RELEASES.md)" \
  "[ \"\$(sha256sum '$W/instr.gci' | cut -c1-64)\" = $V2_SHA ] &&
   grep -q '^| \`mdj_instrument_v2.gci\` | \`$V2_SHA\` | \*\*CLEARED\*\*' docs/RELEASES.md"
[ -f "$W/player_test.gci" ] &&
  echo "        player test image sha256 $(sha256sum "$W/player_test.gci" | cut -c1-64) (TEST ONLY, docs/RELEASES.md)"
chk image.player_refuses "the player builder refuses to run without --test-only, and an output name the unit's updater would list" \
  "! python3 -I firmware/build_player_fw.py '$ORIG' -o '$W/x.gci' --player '$W/arm/mdj_player.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' --netd '$W/arm/mdj_netd.armv5' >/dev/null 2>&1 &&
   ! python3 -I firmware/build_player_fw.py '$ORIG' -o '$W/cdmpnext_update_6.10.gci' --test-only --player '$W/arm/mdj_player.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' --netd '$W/arm/mdj_netd.armv5' >/dev/null 2>&1 &&
   [ ! -e '$W/cdmpnext_update_6.10.gci' ] &&
   [ ! -e '$W/x.gci' ]"
chk image.no_overwrite "both builders refuse to write over the stock file, the instrument builder an updater name too" \
  "cp '$ORIG' '$W/stockcopy.gci' &&
   ! python3 -I firmware/build_instrument_fw.py '$W/stockcopy.gci' -o '$W/stockcopy.gci' --probe '$W/arm/mdj_probe.armv5' >/dev/null 2>&1 &&
   ! python3 -I firmware/build_player_fw.py '$W/stockcopy.gci' -o '$W/stockcopy.gci' --test-only --player '$W/arm/mdj_player.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' --netd '$W/arm/mdj_netd.armv5' >/dev/null 2>&1 &&
   [ \"\$(sha256sum '$W/stockcopy.gci' | cut -c1-64)\" = $STOCK_SHA ] &&
   ! python3 -I firmware/build_instrument_fw.py '$ORIG' -o '$W/cdmpnext_update_6.10.gci' --probe '$W/arm/mdj_probe.armv5' >/dev/null 2>&1 &&
   [ ! -e '$W/cdmpnext_update_6.10.gci' ]"
sed -n 's/^\[zopfli\]/        the player TEST image: initramfs gzip/p' "$W/player.log" 2>/dev/null
sed -n 's/^\[zopfli\]/        the ADD-ON image: initramfs gzip/p' "$W/addon.log" 2>/dev/null
chk image.addon_pinned "... and is BYTE-IDENTICAL to the recorded mdj_addon.gci (sha256 f96eb97d..., docs/RELEASES.md)" \
  "[ \"\$(sha256sum '$W/addon.gci' | cut -c1-64)\" = $V3_SHA ] &&
   grep -q '^| \`mdj_addon.gci\` | \`$V3_SHA\`' docs/RELEASES.md"
chk image.addon_refuses "the add-on builder refuses to write over the stock file, and an updater name" \
  "! python3 -I firmware/build_addon_fw.py '$ORIG' -o '$W/cdmpnext_update_6.10.gci' --player '$W/arm/mdj_player.armv5' --netd '$W/arm/mdj_netd.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' >/dev/null 2>&1 &&
   [ ! -e '$W/cdmpnext_update_6.10.gci' ] &&
   ! python3 -I firmware/build_addon_fw.py '$W/stockcopy.gci' -o '$W/stockcopy.gci' --player '$W/arm/mdj_player.armv5' --netd '$W/arm/mdj_netd.armv5' --input-test '$W/arm/mdj_input_test.armv5' --output-test '$W/arm/mdj_output_test.armv5' >/dev/null 2>&1 &&
   [ \"\$(sha256sum '$W/stockcopy.gci' | cut -c1-64)\" = $STOCK_SHA ]"
# the members each image changes, and no other
IMEMB="etc/rc.d/rc.local usr/bin/mdj_probe usr/bin/mdj_dryrun_checker.sh usr/bin/mdj_dryrun_wrapper.sh"
PMEMB="usr/bin/mdj_player usr/bin/mdj_checker.sh usr/bin/cdmp_next_checker.sh etc/mdj_build.txt usr/bin/mdj_input_test \
usr/bin/mdj_output_test usr/bin/mdj_netd"
AMEMB="etc/rc.d/rc.local usr/bin/mdj_checker.sh usr/bin/mdj_report usr/bin/mdj_player usr/bin/mdj_netd \
usr/bin/mdj_input_test usr/bin/mdj_output_test etc/mdj_build.txt"
chk image.own_members "compared with stock, each image changes exactly its own members and removes nothing" \
  "python3 -I firmware/gci_members.py '$W/instr.gci' --changed-vs '$ORIG' $IMEMB &&
   python3 -I firmware/gci_members.py '$W/player_test.gci' --changed-vs '$ORIG' $PMEMB &&
   python3 -I firmware/gci_members.py '$W/addon.gci' --changed-vs '$ORIG' $AMEMB"
chk image.fresh_members "the members the kernel will leave are this tree's sources and fresh builds" \
  "python3 -I firmware/gci_members.py '$W/instr.gci' --expect usr/bin/mdj_probe='$W/arm/mdj_probe.armv5' usr/bin/mdj_dryrun_checker.sh=player/boot/mdj_checker.sh usr/bin/mdj_dryrun_wrapper.sh=player/boot/checker_wrapper.sh etc/rc.d/rc.local='$W/rc.local.instr' &&
   python3 -I firmware/gci_members.py '$W/player_test.gci' --expect usr/bin/mdj_player='$W/arm/mdj_player.armv5' usr/bin/mdj_checker.sh=player/boot/mdj_checker.sh usr/bin/cdmp_next_checker.sh=player/boot/checker_wrapper.sh usr/bin/mdj_input_test='$W/arm/mdj_input_test.armv5' usr/bin/mdj_output_test='$W/arm/mdj_output_test.armv5' usr/bin/mdj_netd='$W/arm/mdj_netd.armv5' &&
   printf '#!/bin/sh\n' > '$W/addon_report.expect' &&
   cat firmware/instrument/mdj_logger.sh >> '$W/addon_report.expect' &&
   python3 -I firmware/gci_members.py '$W/addon.gci' --expect etc/rc.d/rc.local='$W/rc.local.addon' usr/bin/mdj_checker.sh=player/boot/mdj_checker.sh usr/bin/mdj_report='$W/addon_report.expect' usr/bin/mdj_player='$W/arm/mdj_player.armv5' usr/bin/mdj_netd='$W/arm/mdj_netd.armv5' usr/bin/mdj_input_test='$W/arm/mdj_input_test.armv5' usr/bin/mdj_output_test='$W/arm/mdj_output_test.armv5'"
chk image.rom_rules "every image satisfies every boot-ROM rule" \
  "python3 -I firmware/sbv2_pack.py '$ORIG' --check '$ORIG' '$W/instr.gci' '$W/player_test.gci' '$W/addon.gci' | kept | grep -q 'SB CHECK PASSED'"
# has to have: root
chk image.independent "other people's code accepts every image and unpacks it as ours does" \
  "bash firmware/imgverify/imgverify.sh '$ORIG' '$W/instr.gci' '$W/player_test.gci' '$W/addon.gci' > '$W/imgverify.txt' 2>&1 &&
   grep -q 'ALL CHECKS PASSED' '$W/imgverify.txt'"
chk image.updater "the unit's own updater accepts every image and refuses two damaged ones" \
  "bash firmware/kobs_imgverify.sh '$W/stockroot' '$ORIG' '$W/instr.gci' '$W/player_test.gci' '$W/addon.gci' | kept | grep -q 'KOBS IMGVERIFY PASSED' &&
   python3 -c \"d=bytearray(open('$W/instr.gci','rb').read()); d[-40]^=1; open('$W/damaged1.gci','wb').write(d); d=bytearray(open('$W/instr.gci','rb').read()); d[0x30]^=1; open('$W/damaged2.gci','wb').write(d)\" &&
   ! bash firmware/kobs_imgverify.sh '$W/stockroot' '$W/damaged1.gci' >/dev/null 2>&1 &&
   ! bash firmware/kobs_imgverify.sh '$W/stockroot' '$W/damaged2.gci' >/dev/null 2>&1"

section "4. the instrumentation logger, as the box runs it (firmware/instrument/test_logger.sh)"
if [ "$(id -u)" = 0 ] && [ -e /proc/sys/fs/binfmt_misc/qemu-arm ] &&
   grep -q '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm; then
  chk logger.members "the logger's members are taken out of the built image" \
    "python3 -I firmware/gci_members.py '$W/instr.gci' --extract '$W/instrmembers' $IMEMB"
  chk logger.box "the logger as the box runs it: the stock rootfs in a chroot, the box's BusyBox ash" \
    "bash firmware/instrument/test_logger.sh '$W/stockroot' '$W/instrmembers' '$W/lt' > '$W/lt.txt' 2>&1 &&
     grep -q '^51 passed, 0 failed' '$W/lt.txt'"
  chk addon.members "the add-on's members are taken out of the built image" \
    "python3 -I firmware/gci_members.py '$W/addon.gci' --extract '$W/addonmembers' $AMEMB"
  chk addon.box "the add-on's dispatcher as the box runs it" \
    "bash firmware/addon/test_addon.sh '$W/stockroot' '$W/addonmembers' '$W/lta' > '$W/lta.txt' 2>&1 &&
     grep -q '^9 passed, 0 failed' '$W/lta.txt'"
else need "logger.members to addon.box (4 checks): the logger test needs root and binfmt_misc with qemu-arm (F flag): setup.sh registers it"; fi

section "5. player: host builds + tests (player/)"
# the library's facts that the checks below compare are read from the export and held to their pins (tests/libpin.py), and
# MDJ_REAL's three tracks are found by what they are (tests/real_tracks.py): nothing here names them (DECISIONS Q85)
LIB_TRACKS='(unpinned)'
A_TITLE='(unpinned)' A_ARTIST='(unpinned)' A_FILE='(unpinned)'
B_TITLE='(unpinned)' B_ARTIST='(unpinned)'
RA='' RB='' RC=''
if [ -f "$PDB" ]; then                       # (without it only in a run with --only)
  eval "$(python3 -I player/tests/libpin.py "$PDB" --shell)"
  [ -z "${MDJ_REAL:-}" ] || eval "$(python3 -I player/tests/real_tracks.py "$MDJ_REAL" "$PDB")"
fi
cd player
chk deck.build "deck_test builds" \
  "gcc -O2 -std=gnu11 -Wall -Werror=implicit-function-declaration -Isrc -o '$W/deck_test' tests/deck_test.c -lm"
chk deck.no_export "deck_test passes without the owner's analysis file, as anybody can run it" \
  "CUE_EXT=/nowhere '$W/deck_test' > '$W/deck_no_export.txt' &&
   grep -q 'ALL DECK TESTS PASSED' '$W/deck_no_export.txt'"
chk deck.host "deck_test passes" \
  "CUE_EXT='$EXT' '$W/deck_test' | kept | grep -q 'ALL DECK TESTS PASSED'"
chk deck.tempo_rates "deck_test [19]: MASTER TEMPO and KEY SHIFT keep the tempo at every sample rate" \
  "CUE_EXT='$EXT' '$W/deck_test' > '$W/dall.txt';
   sed -n '/^\[19\]/,/^\[20\]/p' '$W/dall.txt' > '$W/d19.txt';
   [ \$(grep -c '^  ok' '$W/d19.txt') = 14 ] &&
   ! grep -q 'FAIL' '$W/d19.txt'"
ran deck.tempo_rates && echo "        ($(grep -c '  ok' "$W/dall.txt") checks)"
chk deck.slip_returns "deck_test [20]: every way into a slip returns to where the track would have been" \
  "sed -n '/^\[20\]/,/^\$/p' '$W/dall.txt' > '$W/d20.txt';
   [ \$(grep -c '^  ok' '$W/d20.txt') = 40 ] &&
   ! grep -q 'FAIL' '$W/d20.txt'"
chk deck.stretcher_out "deck_test [21]: playback leaving the stretcher goes on from the frame being heard" \
  "sed -n '/^\[21\]/,/^\$/p' '$W/dall.txt' > '$W/d21.txt';
   [ \$(grep -c '^  ok' '$W/d21.txt') = 13 ] &&
   ! grep -q 'FAIL' '$W/d21.txt'"
chk source.self "the reader of the source takes it as the compiler does, and no fact of source_words.txt can break unseen" \
  "python3 -I -B tests/csrc.py --selftest '$W/csrc' > '$W/csrc.txt' 2>&1 &&
   says '$W/csrc.txt' 'CSRC SELFTEST PASSED: 54 of 54' &&
   python3 -I -B tests/source_words.py --selftest > '$W/source_words.txt' 2>&1 &&
   says '$W/source_words.txt' 'SOURCE WORDS SELFTEST PASSED: 134 facts, broken in 942 ways; 11 wrong lists refused'"
chk source.thread_starts "every thread of the player starts through mdj_thread_start, with its explicit stack" \
  "words 18"
chk clang.deck_lock "the deck and its pointer are touched and handed on only with the deck lock held, on every path of the source" \
  "python3 -I -B tests/clang_check.py deck_lock '$W/clang' > '$W/clang_lock.txt' 2>&1 &&
   says '$W/clang_lock.txt' 'CLANG deck_lock RIGHT: 0 finding(s) accepted, 4 functions not judged'"
chk clang.audio_thread "the audio thread and all it calls allocate nothing and print nothing, on every path" \
  "python3 -I -B tests/clang_check.py audio_thread '$W/clang' > '$W/clang_audio.txt' 2>&1 &&
   says '$W/clang_audio.txt' 'CLANG audio_thread RIGHT: 6 finding(s) accepted, 16 calls allowed'"
chk clang.warnings "the player compiles with clang's plain warnings, but for a short list with reasons" \
  "python3 -I -B tests/clang_check.py warnings '$W/clang' > '$W/clang_warnings.txt' 2>&1 &&
   says '$W/clang_warnings.txt' 'CLANG warnings RIGHT: 7 finding(s) accepted'"
chk clang.self "the three find every planted mistake, at least one for each flag, in the words of its own rule" \
  "python3 -I -B tests/clang_check.py --selftest '$W/clang' > '$W/clang_self.txt' 2>&1 &&
   says '$W/clang_self.txt' 'CLANG SELFTEST PASSED: 43 of 43 planted mistakes found by their own rule, none with other blanks in the marks'"
chk reach.threads "what the audio thread and the 1 ms reader reach and name of the player's state is on lists, and only the main loop asks for the deck without the lock" \
  "python3 -I -B tests/reach_check.py '$W/reach' > '$W/reach.txt' 2>&1 &&
   says '$W/reach.txt' \"REACH RIGHT: 25 functions allowed to the audio thread, 16 to the 1 ms reader, 5 that call through a pointer, 5 that print; 8 and 7 parts of the player's state, 7 to a save's job; 8 threads, none leads to app_has_deck, app_ld_finish, app_unload, which are the main loop's\""
chk reach.self "a malloc, a print, a message, a file, a setting, a callback and two questions for the deck, planted, are found on their paths" \
  "python3 -I -B tests/reach_check.py --selftest '$W/reach' > '$W/reach_self.txt' 2>&1 &&
   says '$W/reach_self.txt' 'REACH SELFTEST PASSED: 23 of 23 planted calls found'"
if [ -x "${CLANG_FORMAT:-$HOME/.cache/mdj/clang-format-22.1.8/clang-format}" ]; then
  chk source.format "the player's C and the C of its tests are laid out one step a line, as .clang-format says" \
    "bash ../tools/format.sh --check > '$W/format.txt' &&
     says '$W/format.txt' 'FORMAT RIGHT: 33 files are left alone, and 54 lines in the others'"
  chk format.self "what is not laid out so is told by file and line, and nothing passes that could not be asked" \
    "bash ../tools/format.sh --selftest '$W/format' > '$W/format_self.txt' &&
     says '$W/format_self.txt' 'FORMAT SELFTEST PASSED: 14 cases'"
else pskip "source.format, format.self: the layout of the source (clang-format 22.1.8: setup.sh fetches it)"; fi
chk source.principles "no new \`long\` for a size, one clock, one way to share a word" \
  "python3 -I -B tests/principles_check.py --selftest > '$W/principles_self.txt' 2>&1 &&
   says '$W/principles_self.txt' 'PRINCIPLES SELFTEST PASSED: 10 of 10' &&
   python3 -I -B tests/principles_check.py > '$W/principles.txt' 2>&1 &&
   says '$W/principles.txt' 'PRINCIPLES HOLD: 48 long, 2 clock, 21 atomic'"
chk thread_stack.host "a thread of the player's has mdj_thread.h's stack, measured in the thread itself" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/thread_stack' tests/thread_stack_test.c -lpthread &&
   '$W/thread_stack' > '$W/thread_stack.txt' &&
   grep -qx 'THREAD STACK TEST PASSED' '$W/thread_stack.txt'"
chk scratch.build "scratch_test builds" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/scratch_test' tests/scratch_test.c -lm"
chk scratch.host "scratch_test: the platter's position tracking neither jitters nor drifts" \
  "'$W/scratch_test' | kept | grep -q '^PASSED'"
ran scratch.host && "$W/scratch_test" 2>/dev/null | sed -n '3,12p' | sed 's/^/        /'
chk sync.host "sync_test: simulated players follow, take over and hand on the tempo" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/sync_test' tests/sync_test.c -lm &&
   '$W/sync_test' | kept | grep -q '^PASSED'"
chk link.host "link_test: the beacon and the LINK file service on loopback" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/link_test' tests/link_test.c -lpthread &&
   rm -rf '$W/lt' &&
   mkdir -p '$W/lt' &&
   timeout 120 '$W/link_test' '$W/lt' | kept | grep -q '^PASSED'"
chk link.peer_tool "tools/mdj_link_peer.py speaks the player's beacon and reads its file service" \
  "H=\$('$W/link_test' '$W/lt2' 2>/dev/null | kept | sed -n 's/^  wire: //p');
   [ -n \"\$H\" ] &&
   python3 -I ../tools/mdj_link_peer.py --decode \$H | kept | grep -qx 'id=305419896 num=3 serving=True has_track=True key=14 key_shift=-2 track_id=522 name=MDJ 2a3f' &&
   rm -rf '$W/srv' &&
   mkdir -p '$W/srv/Contents' &&
   head -c 1048576 /dev/urandom > '$W/srv/Contents/t.bin' &&
   {
     '$W/link_test' --serve '$W/srv' 27411 8 > '$W/srv.out' 2>&1 &
   } &&
     sleep 1 &&
     python3 -I ../tools/mdj_link_peer.py --tport 27411 get 127.0.0.1 Contents/t.bin '$W/got.bin' &&
     cmp '$W/got.bin' '$W/srv/Contents/t.bin' &&
     ! python3 -I ../tools/mdj_link_peer.py --tport 27411 stat 127.0.0.1 ../etc/passwd >/dev/null"
chk sync_link.asan "sync_test and link_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/sync_san' tests/sync_test.c -lm &&
   '$W/sync_san' | kept | grep -q '^PASSED' &&
   gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/link_san' tests/link_test.c -lpthread &&
   rm -rf '$W/lts' &&
   mkdir -p '$W/lts' &&
   timeout 180 '$W/link_san' '$W/lts' | kept | grep -q '^PASSED'"
chk prolink.host "prolink_test under ASan+UBSan: every Pro DJ Link packet, cut short and random ones too" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/prolink_test' tests/prolink_test.c &&
   '$W/prolink_test' > '$W/plt0.txt' &&
   grep -q '^PASSED' '$W/plt0.txt'"
chk prolink.peer_tool "tools/mdj_prolink_peer.py decodes the player's status and beat packets" \
  "HS=\$(sed -n 's/^  status wire: //p' '$W/plt0.txt');
   HB=\$(sed -n 's/^  beat wire: //p' '$W/plt0.txt');
   [ -n \"\$HS\" ] &&
   [ -n \"\$HB\" ] &&
   python3 -I ../tools/mdj_prolink_peer.py --decode-status \$HS | kept | grep -qx 'bb=1 beat=33 bpm100=13201 cue=511 dev=2 flags=228 fw=A.55 kind=10 length=284 mh=255 mm=1 mv=32768 name=MDJ-900 p1=3 p2=250 p3=9 packet=99 pitch1=1016594 pitch2=1016594 pitch3=1016594 pitch4=1016594 port=50002 slot=3 sub=4 sync_n=7 track_dev=2 track_id=200 ttype=1' &&
   python3 -I ../tools/mdj_prolink_peer.py --decode-beat \$HB | kept | grep -qx 'bb=2 bpm100=13201 dev=3 eighth_beat=3636 fourth_beat=1818 kind=40 name=MDJ-900 next_bar=1363 next_beat=454 pitch=1048576 port=50001 second_bar=2727 second_beat=909 sub=0'"
chk plnet.host "plnet_test under ASan+UBSan: the three Pro DJ Link sockets and the beat thread" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/plnet_test' tests/plnet_test.c -lpthread &&
   { '$W/plnet_test' > '$W/plnet_prio.txt'; grep -q '^PASSED' '$W/plnet_prio.txt'; }"
# beat_priority FILE: what the kernel gave the beat thread, as plnet_test has it from the kernel for that thread: "granted", the
# SCHED_FIFO 45 it asked for, or "refused", where a run may have no real-time priority (no root, or a container without one)
beat_priority() {
  if grep -q "^  ok .*as the kernel reports it: .*(SCHED_FIFO 45, as it asked)" "$1" 2> /dev/null; then echo granted
  elif grep -q "^  ok .*as the kernel reports it: .*(SCHED_OTHER: this run may have no real-time priority" "$1" 2> /dev/null; then echo refused
  else echo "not said"
  fi
}
if [ "$(beat_priority "$W/plnet_prio.txt")" != refused ]; then
  # needs: plnet.host
  chk plnet.granted "... and this kernel granted the beat thread SCHED_FIFO 45 in that run, on the thread itself (SAFETY D5)" \
    "[ \"\$(beat_priority '$W/plnet_prio.txt')\" = granted ]"
else need "plnet.granted: the beat thread at SCHED_FIFO 45, granted by the kernel (SAFETY D5; the review of test player 6l, its L4): this kernel refused it to this run"; fi
chk beatclaim.host "beatclaim_test under ASan+UBSan: a beat is never sent twice, nor counted as superseded once taken" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/beatclaim_test' tests/beatclaim_test.c -lpthread &&
   '$W/beatclaim_test' > '$W/beatclaim_test.out' &&
   grep -q '^PASSED' '$W/beatclaim_test.out'"
chk beatwait.host "the beat thread sleeps between beats whatever its wait returns" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/beatwait_test' tests/beatwait_test.c -lpthread &&
   '$W/beatwait_test' > '$W/beatwait_test.out' &&
   grep -q '^PASSED' '$W/beatwait_test.out'"
chk beatwait.asan "beatwait_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/beatwait_san' tests/beatwait_test.c -lpthread &&
   '$W/beatwait_san' > '$W/beatwait_san.out' &&
   grep -q '^PASSED' '$W/beatwait_san.out'"
chk decprio.host "the decoder thread's priority follows its margins" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/decprio_test' tests/decprio_test.c -lpthread &&
   '$W/decprio_test' > '$W/decprio_test.out' &&
   grep -q '^PASSED' '$W/decprio_test.out' &&
   [ \$(grep -c '^  ok' '$W/decprio_test.out') = 29 ]"
chk decprio.asan "decprio_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/decprio_san' tests/decprio_test.c -lpthread &&
   '$W/decprio_san' > '$W/decprio_san.out' &&
   grep -q '^PASSED' '$W/decprio_san.out' &&
   [ \$(grep -c '^  ok' '$W/decprio_san.out') = 29 ]"
# decprio_shares PROGRAM ...: the decoder's share of a processor at its two levels, by this build of decprio_test
decprio_shares() {
  local said="$W/checks/$CHECK/shares.txt"
  "$@" --shares > "$said" && grep -q '^PASSED' "$said" && [ "$(grep -c '^  ok' "$said")" = 5 ]
}
# nice_room: the two levels stand ten nice values apart, and this run may begin at 9 or less (root may at any)
nice_room() { [ "$(nice -n -20 nice 2> /dev/null)" -le 9 ]; }
if nice_room; then
  # needs: decprio.host decprio.asan
  chk decprio.shares "... and at its two levels the decoder has its share of a processor beside busy threads" \
    "decprio_shares '$W/decprio_test' && decprio_shares '$W/decprio_san'"
else need "decprio.shares: the decoder's share of a processor at its two levels: start the run without nice, or with 9 at most (its two levels stand ten nice values apart); this one has $(nice)"; fi
chk rotary.host "the BROWSE knob's false counts are dropped" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/rotary_test' tests/rotary_test.c &&
   '$W/rotary_test' > '$W/rotary_test.out' &&
   grep -q '^PASSED' '$W/rotary_test.out'"
chk rotary.asan "rotary_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/rotary_san' tests/rotary_test.c &&
   '$W/rotary_san' > '$W/rotary_san.out' &&
   grep -q '^PASSED' '$W/rotary_san.out'"
chk transport.host "transport_test: CUE held then PLAY, and SLIP from a paused deck" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/transport_test' tests/transport_test.c -lm &&
   '$W/transport_test' > '$W/transport_test.out' &&
   grep -q '^TRANSPORT TEST PASSED' '$W/transport_test.out'"
chk transport.asan "transport_test under ASan+UBSan with leak checks" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/transport_san' tests/transport_test.c -lm &&
   '$W/transport_san' > '$W/transport_san.out' &&
   grep -q '^TRANSPORT TEST PASSED' '$W/transport_san.out'"
chk transport.autoloop "transport_test [3]: AUTO LOOP stays in phase with QUANTIZE" \
  "sed -n '/^\[3\]/,/^\[4\]/p' '$W/transport_test.out' > '$W/tt3.txt';
   [ \$(grep -c '^  ok' '$W/tt3.txt') = 19 ] &&
   ! grep -q 'FAIL' '$W/tt3.txt'"
chk transport.jog_paused "transport_test [4]: the jog moves a paused deck" \
  "sed -n '/^\[4\]/,/^TRANSPORT TEST/p' '$W/transport_test.out' > '$W/tt4.txt';
   [ \$(grep -c '^  ok' '$W/tt4.txt') = 22 ] &&
   ! grep -q 'FAIL' '$W/tt4.txt'"
chk transport.slip_pause "transport_test [5]: SLIP PAUSE in VINYL mode only" \
  "sed -n '/^\[5\]/,/^\[6\]/p' '$W/transport_test.out' > '$W/tt5.txt';
   [ \$(grep -c '^  ok' '$W/tt5.txt') = 10 ] &&
   ! grep -q 'FAIL' '$W/tt5.txt'"
chk transport.slip_set_paused "transport_test [6]: a loop or REV set on a plain pause slips from PLAY on" \
  "sed -n '/^\[6\]/,/^\[7\]/p' '$W/transport_test.out' > '$W/tt6.txt';
   [ \$(grep -c '^  ok' '$W/tt6.txt') = 14 ] &&
   ! grep -q 'FAIL' '$W/tt6.txt'"
chk transport.search_tap "transport_test [7]: SEARCH's tap steps a paused deck half a CD frame" \
  "sed -n '/^\[7\]/,/^TRANSPORT TEST/p' '$W/transport_test.out' > '$W/tt7.txt';
   [ \$(grep -c '^  ok' '$W/tt7.txt') = 14 ] &&
   ! grep -q 'FAIL' '$W/tt7.txt'"
chk syscall_audit.table "the syscall audit's 2.6.31 table holds none of the stock kernel's empty slots" \
  "python3 -I tests/syscall_audit.py --selftest > '$W/syscall_audit_table.out' &&
   grep -qx \"syscall_audit table: none of the stock kernel's 30 empty slots, pinned whole (acct 51, alarm 27, epoll_pwait 346, get_mempolicy 320, getrlimit 76, kexec_load 347, lookup_dcookie 249, mbind 319, move_pages 344, mq_getsetattr 279, mq_notify 278, mq_open 274, mq_timedreceive 277, mq_timedsend 276, mq_unlink 275, pciconfig_iobase 271, pciconfig_read 272, pciconfig_write 273, perf_event_open 364, ppoll 336, pselect6 335, quotactl 131, select 82, set_mempolicy 321, signal 48, swapoff 115, swapon 87, umount 22, utime 30, vserver 313), is in the 2.6.31 table of 296 calls; each of the 14 musl time64 calls allowed falls back to a call in it; 3 planted lists refused (alarm renamed vhangup, alarm misspelt alarmx, alarm renumbered 28)\" '$W/syscall_audit_table.out'"
chk prolink_interop.self "the network sessions' beat accounting counts right on made-up sessions" \
  "python3 -I tests/prolink_interop.py --selftest > '$W/prolink_selftest.out' &&
   grep -q '^prolink_interop selftest: passed (19 sessions and 3 figures changed on the clean one' '$W/prolink_selftest.out'"
chk replace_order.self "the write-order checker catches each planted bad trace" \
  "python3 -I tests/replace_order.py --selftest > '$W/replace_order_selftest.out' &&
   grep -q '^replace_order selftest: caught 84 planted traces$' '$W/replace_order_selftest.out' &&
   grep -q '^replace_order selftest: passed 14 good traces$' '$W/replace_order_selftest.out'"
chk syscall_audit.self "the syscall audit catches each planted call and refuses an empty trace" \
  "python3 -I tests/syscall_audit.py --selftest > '$W/syscall_audit_selftest.out' &&
   grep -qx 'syscall_audit selftest: passed (34 planted calls caught, 5 harmless passed; 3 planted empty-slot lists refused; 3 --extra traces that add nothing refused (missing, empty, no call), each with its own message, the audit stopping on them with exit 3 before it traced anything; 1 traced one read; 4 usage errors refused with the usage line and exit 2: no argument, three paths, --extra last, --extra without a value)' '$W/syscall_audit_selftest.out'"
chk stall_check.self "the beat checker catches each planted trace by its own rule" \
  "python3 -I tests/stall_check.py --selftest > '$W/stall_selftest.out' &&
   grep -q '^STALL CHECK SELFTEST PASSED (64 plants, 9 clean traces)$' '$W/stall_selftest.out'"
chk outclock.host "outclock_test under ASan+UBSan: where the DAC is" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/outclock_test' tests/outclock_test.c -lm &&
   '$W/outclock_test' > '$W/oct.txt' &&
   grep -q '^PASSED' '$W/oct.txt'"
chk lib.host "lib_test under ASan+UBSan on the real export: the library's arrays sized to its rows" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/lib_test' tests/lib_test.c &&
   TMPDIR='$W' '$W/lib_test' '$PDB' > '$W/lib_test_san.out' 2>&1 &&
   grep -q '^PASSED' '$W/lib_test_san.out'"
chk keylock.build "keylock_test builds" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/keylock_test' tests/keylock_test.c -lm"
chk keylock.splice "keylock_test: the two tones come out bit for bit as SoundTouch 2.4.1 gives them" \
  "'$W/keylock_test' splice > '$W/kl_splice.out' &&
   [ \$(grep -c '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/kl_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/kl_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   duration error' '$W/kl_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   output pitch' '$W/kl_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   identity SNR' '$W/kl_splice.out') = 1 ] &&
   [ \$(grep -c '^  ok' '$W/kl_splice.out') = 33 ] &&
   ! grep -q 'FAIL' '$W/kl_splice.out' &&
   grep -q '^KEYLOCK SPLICE: 8 ratios, 0 failure(s)\$' '$W/kl_splice.out' &&
   grep -q '^KEYLOCK TEST PASSED\$' '$W/kl_splice.out' &&
   '$W/keylock_test' | kept | grep -q PASSED &&
   '$W/keylock_test' 1.0 | kept | grep -q PASSED"
chk keylock.host "keylock_test: SoundTouch's TDStretch in integer C, its search spread over the periods" \
  "'$W/keylock_test' > '$W/kl.out';
   sed -n '/^KEYLOCK \[1\] to \[6\] (/,/^KEYLOCK \[1\] to \[6\]: /p' '$W/kl.out' > '$W/kl16.txt';
   [ \$(grep -c '^  ok' '$W/kl16.txt') = 19 ] &&
   ! grep -q 'FAIL' '$W/kl16.txt' &&
   grep -q '^KEYLOCK \[1\] to \[6\]: 0 failure(s)\$' '$W/kl16.txt'"
chk keylock.asan "keylock_test under ASan+UBSan with leak checks" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/keylock_san' tests/keylock_test.c -lm &&
   '$W/keylock_san' > '$W/kl_san.out' 2>&1;
   sed -n '/^KEYLOCK \[1\] to \[6\] (/,/^KEYLOCK \[1\] to \[6\]: /p' '$W/kl_san.out' > '$W/kl_san16.txt';
   sed -n '1,/^KEYLOCK \[1\] to \[6\] (/p' '$W/kl_san.out' > '$W/kl_san0.txt';
   [ \$(grep -c '^  ok' '$W/kl_san16.txt') = 19 ] &&
   ! grep -q 'FAIL' '$W/kl_san16.txt' &&
   grep -q '^KEYLOCK \[1\] to \[6\]: 0 failure(s)\$' '$W/kl_san16.txt' &&
   grep -q '^  ok   duration error' '$W/kl_san0.txt' &&
   grep -q '^  ok   output pitch 440' '$W/kl_san0.txt' &&
   grep -q '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/kl_san0.txt' &&
   grep -q '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/kl_san0.txt' &&
   [ \$(grep -c '^  ok' '$W/kl_san0.txt') = 4 ] &&
   ! grep -q 'FAIL' '$W/kl_san0.txt' &&
   ! grep -q 'runtime error\|Sanitizer' '$W/kl_san.out' &&
   '$W/keylock_san' 1.0 > '$W/kl_san1.out' 2>&1 &&
   grep -q '^KEYLOCK TEST PASSED' '$W/kl_san1.out' &&
   '$W/keylock_san' splice > '$W/kl_san_splice.out' 2>&1 &&
   [ \$(grep -c '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/kl_san_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/kl_san_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   duration error' '$W/kl_san_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   output pitch' '$W/kl_san_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   identity SNR' '$W/kl_san_splice.out') = 1 ] &&
   [ \$(grep -c '^  ok' '$W/kl_san_splice.out') = 33 ] &&
   ! grep -q 'FAIL' '$W/kl_san_splice.out' &&
   grep -q '^KEYLOCK SPLICE: 8 ratios, 0 failure(s)\$' '$W/kl_san_splice.out' &&
   grep -q '^KEYLOCK TEST PASSED\$' '$W/kl_san_splice.out' &&
   ! grep -q 'runtime error\|Sanitizer' '$W/kl_san_splice.out'"
chk bigfont.host "bigfont_test: the big font keeps glyphs only for what the player draws in it" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/bigfont_test' tests/bigfont_test.c &&
   '$W/bigfont_test' | kept | grep -q '^PASSED: 0 failure' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/bigfont_san' tests/bigfont_test.c &&
   '$W/bigfont_san' | kept | grep -q '^PASSED: 0 failure' &&
   words 1"
chk ui.build "ui_test builds" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/ui_test' tests/ui_test.c"
chk ui.host "ui_test renders the deck and the browser from the real export" \
  "'$W/ui_test' '$EXT' '$DAT' '$PDB' '$W/deck.ppm' '$W/browse.ppm' | kept | grep -q 'PPTH' &&
   [ -s '$W/deck.ppm' ] &&
   [ -s '$W/browse.ppm' ]"
chk ui.memory_cues "ui_test: named memory cues and the beat countdown render" \
  "MEMDEMO=1 '$W/ui_test' '$EXT' '$DAT' '$PDB' '$W/deck_mem.ppm' | kept | grep -q 'MEMDEMO: 2 memory points' &&
   [ -s '$W/deck_mem.ppm' ] &&
   ! cmp -s '$W/deck_mem.ppm' '$W/deck.ppm'"
chk onbox.compile "mdj_input_test and mdj_output_test compile" \
  "gcc -O2 -std=gnu11 -fsyntax-only -Isrc onbox/mdj_input_test.c &&
   gcc -O2 -std=gnu11 -fsyntax-only -Isrc onbox/mdj_output_test.c"
chk input_tool.host "mdj_input_test fed a file of records, host and under ASan+UBSan" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/mdj_input_test' onbox/mdj_input_test.c &&
   python3 -I tests/input_tool_check.py '$W' '$W/mdj_input_test' > '$W/input_tool.out' &&
   grep -q '^PASSED' '$W/input_tool.out' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/mdj_input_test_san' onbox/mdj_input_test.c &&
   python3 -I tests/input_tool_check.py '$W' '$W/mdj_input_test_san' > '$W/input_tool_san.out' &&
   grep -q '^PASSED' '$W/input_tool_san.out'"
chk output_tool.no_paths "mdj_output_test takes no device paths" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/mdj_output_test' onbox/mdj_output_test.c &&
   : > '$W/ot_keyb' &&
   : > '$W/ot_vfd' &&
   ! timeout 60 '$W/mdj_output_test' '$W/ot_keyb' '$W/ot_vfd' > '$W/ot.out' 2>&1 &&
   [ ! -s '$W/ot_keyb' ] &&
   [ ! -s '$W/ot_vfd' ] &&
   grep -q '^open: No such file or directory' '$W/ot.out'"
chk ledproto.host "ledproto_test: the LED records as the stock driver reads them" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/ledproto' tests/ledproto_test.c &&
   TMPDIR='$W' '$W/ledproto' | kept | grep -q 'ALL LED PROTOCOL TESTS PASSED'"
chk ledproto.asan "ledproto_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/ledproto_san' tests/ledproto_test.c &&
   TMPDIR='$W' '$W/ledproto_san' > '$W/ledproto_san.out' &&
   grep -q 'ALL LED PROTOCOL TESTS PASSED' '$W/ledproto_san.out'"
chk audio_safety.host "audio_safety_test, host and ASan+UBSan: the mirror never blocks the audio thread, a crash mutes" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/audio_safety' tests/audio_safety_test.c &&
   '$W/audio_safety' > '$W/audio_safety.out' &&
   grep -q '^PASSED' '$W/audio_safety.out' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/audio_safety_san' tests/audio_safety_test.c &&
   ASAN_OPTIONS=allow_user_segv_handler=1 '$W/audio_safety_san' > '$W/audio_safety_san.out' &&
   grep -q '^PASSED' '$W/audio_safety_san.out'"
chk display_safety.host "display_safety_test, host and ASan+UBSan: the panel after a takeover, its two buffers, no blank" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/display_safety' tests/display_safety_test.c &&
   TMPDIR='$W' '$W/display_safety' > '$W/display_safety.out' &&
   grep -q '^PASSED' '$W/display_safety.out' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/display_safety_san' tests/display_safety_test.c &&
   TMPDIR='$W' '$W/display_safety_san' > '$W/display_safety_san.out' &&
   grep -q '^PASSED' '$W/display_safety_san.out'"
chk ladder.host "ladder_test, host and ASan+UBSan: the buttons as resistor ladders" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/ladder_test' tests/ladder_test.c &&
   TMPDIR='$W' '$W/ladder_test' > '$W/ladder_test.out' &&
   grep -q '^PASSED' '$W/ladder_test.out' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/ladder_test_san' tests/ladder_test.c &&
   TMPDIR='$W' '$W/ladder_test_san' > '$W/ladder_test_san.out' &&
   grep -q '^PASSED' '$W/ladder_test_san.out'"
chk cues.host "cues_test: cue write-back reproduces rekordbox's own bytes" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/cues_test' tests/cues_test.c -lm &&
   mkdir -p '$W/cues' &&
   '$W/cues_test' '$W/cues' '$DAT' '$EXT' | kept | grep -q PASSED"
chk jog.host "jog_test: the jog display's frames and the stock segment map" \
  "gcc -O2 -std=gnu11 -Wall -Werror -Isrc -o '$W/jog_test' tests/jog_test.c &&
   '$W/jog_test' '$W/jog.ppm' | kept | grep -q PASSED"
chk resample.host "resample_test: the 16-tap sinc's quality" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/resample_test' tests/resample_test.c -lm &&
   '$W/resample_test' | kept | grep -q PASSED"
chk resample.antialias "resample_test: the anti-aliasing banks" \
  "'$W/resample_test' | kept | grep -q 'ok   a tone that folds back at 2.0x' &&
   '$W/resample_test' | kept | grep -q 'ok   up to 1.25x the output is bit-identical'"
chk sinc_table.regenerates "the sinc table regenerates identically (gen/mksinc.py)" \
  "python3 -I gen/mksinc.py > '$W/sinc.h' && cmp -s '$W/sinc.h' src/dj/mdj_sinc_table.h"
chk sinc_table.half_regenerates "the half sinc table the player carries regenerates identically" \
  "python3 -I gen/mksinc.py --half > '$W/sinch.h' && cmp -s '$W/sinch.h' src/dj/mdj_sinc_half.h"
chk sinc_table.host "sinc_table_test, host and ASan+UBSan: the banks made at the start are the generator's" \
  "gcc -O2 -std=gnu11 -fwrapv -Wall -Wextra -Werror -Isrc -o '$W/sinc_table_test' tests/sinc_table_test.c &&
   '$W/sinc_table_test' | kept | grep -q 'ALL SINC TABLE TESTS PASSED' &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/sinc_table_san' tests/sinc_table_test.c &&
   '$W/sinc_table_san' | kept | grep -q 'ALL SINC TABLE TESTS PASSED'"
chk art.host "art_test: the JPEG decoder against Pillow" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/art_test' tests/art_test.c &&
   python3 -I -c 'import PIL' 2>/dev/null &&
   mkdir -p '$W/art' &&
   python3 -I tests/art_check.py '$W/art_test' '$W/art' | kept | grep -q ' 0 failure'"
chk art.fuzz "the JPEG decoder's fuzz under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/art_san' tests/art_test.c &&
   for f in t_80x80_v2 t_240x240_v3 t_77x51_v1 prog t_8x8_v1_g; do
     ASAN_OPTIONS=detect_leaks=0 '$W/art_san' fuzz '$W/art/'\$f.jpg 300 | kept | grep -q 'no crash' ||
     exit 1;
   done"
if [ -f "$W/art/scale.jpg" ]; then
  chk ui.artwork "ui_test with artwork: the table parsed, the JPEG decoded into the tiles" \
    "ART='$W/art/scale.jpg' '$W/ui_test' '$EXT' '$DAT' '$PDB' '$W/deck_art.ppm' '$W/browse_art.ppm' > '$W/uiart.txt' &&
     grep -q '299 artwork rows' '$W/uiart.txt' &&
     grep -q 'artwork .*: decoded' '$W/uiart.txt' &&
     ! cmp -s '$W/deck_art.ppm' '$W/deck.ppm' &&
     ! cmp -s '$W/browse_art.ppm' '$W/browse.ppm'"
else pskip "ui.artwork: ui_test artwork render (no Pillow to make a test JPEG)"; fi
chk anlz_read.build "the independent ANLZ reader builds" \
  "gcc -O2 -std=gnu11 -o '$W/anlz_read' tests/anlz_read.c"
chk pdb_read.tracks "an independent reader finds the tracks mdj_library.h finds, and opens no file to write" \
  "python3 -I tests/libpin.py '$PDB' tracks > /dev/null &&
   nowrite tests/pdb_read.py '$PDB' > '$W/pdb_read219.out' &&
   head -1 '$W/pdb_read219.out' | grep -q \"parsed \$LIB_TRACKS tracks\""
chk pdb_read.playlists "both readers find the export's 1,723 playlist entries" \
  "nowrite tests/pdb_read.py '$PDB' > '$W/pdb_read.out' &&
   head -1 '$W/pdb_read.out' | grep -q \"^parsed \$LIB_TRACKS tracks, 1723 playlist entries\\\$\" &&
   TMPDIR='$W' '$W/lib_test' '$PDB' > '$W/lib_test_pl.out' &&
   grep -q \"^lib: \$LIB_TRACKS tracks, .*, 9 playlists, 1723 entries, \" '$W/lib_test_pl.out'"
chk cues.pyrekordbox "rewritten ANLZ files parse with pyrekordbox" \
  "python3 -I -B tests/pyrb_read.py '$W/cues'"
chk parser.fuzz "the export's and the analysis files' parsers under fuzz (ASan+UBSan)" \
  "gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/fuzz' tests/parser_fuzz.c &&
   TMPDIR='$W' '$W/fuzz' '$EXT' '$DAT' '$PDB' 300 &&
   ! ls '$W' | grep -q '^parserfuzz'"
chk src.fuzz "the audio readers under fuzz (ASan+UBSan)" \
  "for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/'\$(basename \$f .c).fz.o;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/src_fuzz' tests/src_fuzz.c '$W'/*.fz.o -lm &&
   TMPDIR='$W' ASAN_OPTIONS=detect_leaks=0 '$W/src_fuzz' tests/testdata/synth_src.wav tests/testdata/synth_src.flac tests/testdata/synth_src24.aiff 500 | kept | grep -q 'SRC FUZZ OK'"
chk pcm_window.tsan "the window between decoder and audio thread has no race under ThreadSanitizer but the one that is none on the unit" \
  "gcc -O1 -g -std=gnu11 -fsanitize=thread -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/tsan_test' tests/tsan_test.c $MAD -lpthread -lm &&
   for s in tests/testdata/synth_caseD_lame.mp3 \"\${MDJ_REAL:+\$RA.mp3}\"; do
     [ -f \"\$s\" ] ||
     continue;
     TSAN_OPTIONS=\"suppressions=$ROOT/player/tests/tsan.supp\" '$W/tsan_test' \"\$s\" > '$W/tsan_window.txt' 2>&1 ||
     exit 1;
     ! '$W/tsan_test' \"\$s\" > '$W/tsan_window.txt' 2>&1 &&
     grep -q 'ThreadSanitizer: data race' '$W/tsan_window.txt' ||
     exit 1;
   done"
if [ -d "${SPLEEN:-$HOME/.cache/mdj/spleen-2.1.0}" ]; then
  chk fonts.regenerate "the fonts regenerate identically from Spleen 2.1.0" \
    "python3 -I gen/mkfonts.py '${SPLEEN:-$HOME/.cache/mdj/spleen-2.1.0}' '$W/fonts.h' >/dev/null &&
     cmp -s '$W/fonts.h' src/common/mdj_fonts.h"
else pskip "fonts.regenerate: font regeneration (SPLEEN=dir with the Spleen 2.1.0 BDFs: setup.sh fetches them)"; fi
chk checker.dry_run "the checker and its wrapper parse; their dry run changes nothing" \
  "sh -n boot/mdj_checker.sh &&
   sh -n boot/checker_wrapper.sh &&
   MDJ_DRYRUN=1 MDJ_DRIVER='$W/nodrv.ko' MDJ_SYSSND='$W/nosys' MDJ_SYSBLOCK='$W/nosysblock' MDJ_DRVDIR='$W/nodrv' MDJ_PLAYER_BIN='$W/noplayer' MDJ_STOCK_BIN='$W/nostock' MDJ_NETD='$W/nonetd' MDJ_LOG='$W/dry.log' sh boot/mdj_checker.sh | kept | grep -q 'DRY RUN end'"
chk link.tsan "the LINK file server against its caller, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fsanitize=thread -Isrc -o '$W/link_tsan' tests/link_test.c -lpthread &&
   rm -rf '$W/ltt' &&
   mkdir -p '$W/ltt' &&
   timeout 300 '$W/link_tsan' '$W/ltt' > '$W/ltt.out' 2>&1 &&
   grep -q '^PASSED' '$W/ltt.out' &&
   ! grep -q ThreadSanitizer '$W/ltt.out' ||
   exit 1;
   S='';
   [ -n \"\${MDJ_REAL:-}\" ] &&
   [ -f \"\$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb\" ] &&
   S=\"\$MDJ_REAL/stick\";
   [ -z \"\$S\" ] ||
   {
     gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/player_tsan' src/mdj_player.c $MAD -lpthread -lm &&
     rm -rf '$W/emptyT' '$W/lkT' &&
     mkdir -p '$W/emptyT' '$W/lkT' &&
     '$W/player_tsan' --sim '$W/simLinkT.raw' tests/testdata/sim_link.txt --shots '$W/lkT' --stick '$W/emptyT' --link-serve \"\$S\" 27213 --link-peer 27213 > '$W/linkT.out' 2>&1 &&
     grep -q 'from the LINK player: ok' '$W/linkT.out' &&
     [ \$(grep -c 'sim: LINK -> browsing' '$W/linkT.out') = 2 ] &&
     ! grep -q ThreadSanitizer '$W/linkT.out';
   }"
chk plnet.tsan "the beat thread against the main loop's posts, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fsanitize=thread -Isrc -o '$W/plnet_tsan' tests/plnet_test.c -lpthread &&
   '$W/plnet_tsan' --no-timing > '$W/plt.out' 2>&1 &&
   grep -q '^PASSED' '$W/plt.out' &&
   ! grep -q ThreadSanitizer '$W/plt.out'"
chk beatclaim.tsan "the beat's claim word, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fsanitize=thread -Isrc -o '$W/beatclaim_tsan' tests/beatclaim_test.c -lpthread &&
   '$W/beatclaim_tsan' > '$W/bct.out' 2>&1 &&
   grep -q '^PASSED' '$W/bct.out' &&
   ! grep -q ThreadSanitizer '$W/bct.out'"
chk probe.host "mdj_probe builds warning-free and runs with 0 failures" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -o '$W/mdj_probe' onbox/mdj_probe.c -lpthread &&
   '$W/mdj_probe' | kept | grep -q 'done: 0 fail'"
chk probe.one_cpu "mdj_probe under a model of the unit's scheduler, on one CPU" \
  "python3 -I tests/probe_tick_test.py onbox/mdj_probe.c '$W/ptick' > '$W/ptick.txt' 2>&1 &&
   grep -qxF 'PROBE TICK TEST PASSED: 24 of 24 checks' '$W/ptick.txt'"
chk netd.host "mdj_netd builds warning-free; its files, log, shell and beacon work over loopback" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -o '$W/mdj_netd' onbox/mdj_netd.c &&
   python3 -I tests/netd_test.py '$W/mdj_netd' | kept | grep -q 'ALL NETD TESTS PASSED'"
chk net_client.commands "tools/mdj_net.py parses and lists its commands" \
  "python3 -I ../tools/mdj_net.py --help | kept | grep -q 'deploy'"
chk net_client.host "tools/mdj_net.py end to end against a loopback mdj_netd" \
  "python3 -I tests/netclient_test.py '$W/mdj_netd' | kept | grep -q 'ALL NET CLIENT TESTS PASSED'"
# has to have: root
chk checker.box "the boot emulator under the box's real BusyBox ash" \
  "CK_BUSYBOX_ROOT='$BBROOT' bash tests/checker_test.sh > '$W/ck_bb.txt' 2>&1;
   grep -q '^PASSED: 97 ok, 0 failure' '$W/ck_bb.txt' &&
   ! grep -q 'skipped: no PID namespace' '$W/ck_bb.txt'"
# has to have: root
chk checker.soak "24 randomised boots under the real BusyBox end where the policy says" \
  "CK_BUSYBOX_ROOT='$BBROOT' python3 -I tests/boot_soak.py --boots 24 --seed 7 --jobs 4 | kept | grep -q '^BOOT SOAK PASSED: 24/24'"
# has to have: root
chk checker.dash "the boot emulator under dash with only the stock applets" \
  "env -u CK_BUSYBOX_ROOT bash tests/checker_test.sh > '$W/ck_dash.txt' 2>&1;
   grep -q '^PASSED: 97 ok, 0 failure' '$W/ck_dash.txt' &&
   grep -q 'dash + host applets' '$W/ck_dash.txt' &&
   ! grep -q 'skipped: no PID namespace' '$W/ck_dash.txt'"
chk stream.host "stream_test: libmad through mdj_mp3's window" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/stream_test' tests/stream_test.c $MAD -lm &&
   for c in '8 3' '12 4' '60 20'; do
     '$W/stream_test' tests/testdata/synth_caseD_lame.mp3 \$c | kept | grep -q PASSED ||
     exit 1;
   done"
chk mad_layers.host "mad_layers_test: libmad decodes Layer III alone, and refuses the rest so that playing goes on" \
  "mkdir -p '$W/mad_layers' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mad_layers_test' tests/mad_layers_test.c $MAD -lm &&
   '$W/mad_layers_test' '$W/mad_layers' > '$W/mad_layers.txt' &&
   grep -qx 'ALL MAD LAYER TESTS PASSED' '$W/mad_layers.txt'"
chk rq_table.host "rq_table_test: libmad's requantization table made at the start is the shipped one" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/rq_table_test' tests/rq_table_test.c src/mp3/bit.c src/mp3/fixed.c src/mp3/huffman.c &&
   '$W/rq_table_test' | kept | grep -q 'ALL RQ TABLE TESTS PASSED'"
chk crc_table.host "crc_table_test: the decoders' CRC tables made at the start are the shipped ones" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/crc_table_test' tests/crc_table_test.c &&
   '$W/crc_table_test' | kept | grep -q 'ALL CRC TABLE TESTS PASSED'"
T3="--track tests/testdata/synth_caseD_lame.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT"
chk player.host "the player builds; its scripted session checks itself against a sequential decode" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/mdj_player' src/mdj_player.c $MAD -lpthread -lm &&
   printf '%s\n' '#include \"dj/mdj_mp3.h\"' 'int main(int c,char**v){(void)c; mdj_mp3_t m; if(mdj_mp3_open(&m,v[1],0))return 1; FILE*o=fopen(v[2],\"wb\"); int16_t b[4096*2]; for(;;){uint32_t n=mdj_mp3_decode(&m,b,4096); if(!n)break; fwrite(b,4,n,o);} fclose(o); return 0;}' > '$W/mp3dump.c' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mp3dump' '$W/mp3dump.c' $MAD &&
   '$W/mp3dump' tests/testdata/synth_caseD_lame.mp3 '$W/ref.raw' &&
   MDJ_SIM_REF='$W/ref.raw' '$W/mdj_player' --sim '$W/sim.raw' tests/testdata/sim_session.txt --shots '$W' $T3 2>&1 | kept | grep -q 'self-check ok'"
chk compare.self "two builds of the player compared, piece by piece and session by session: what differs is named, and nothing else" \
  "python3 -I -B ../tools/objdiff.py --selftest '$W/objdiff' > '$W/objdiff.txt' 2>&1 &&
   says '$W/objdiff.txt' 'OBJDIFF SELFTEST PASSED: 6 pieces of two programs differ, and none of one with itself' &&
   python3 -I -B tests/sessions.py --selftest '$W/sessions' '$W/mdj_player' > '$W/sessions.txt' 2>&1 &&
   says '$W/sessions.txt' 'SESSIONS SELFTEST PASSED: the same beside itself, another sound and other pictures with one setting changed; a program that plays nothing is told'"
chk hatch.host "hatch_test: SHIFT+EJECT hands the unit back to stock" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/hatch_test' tests/hatch_test.c &&
   '$W/hatch_test' | kept | grep -q 'ALL HATCH TESTS PASSED'"
# has to have: root
chk stick.host "stick_test: the player walks the stick's devices as the checker does" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Werror -Isrc -o '$W/stick_test' tests/stick_test.c &&
   '$W/stick_test' | kept | grep -qx 'ALL STICK TESTS PASSED: 0 failure(s)'"
chk player.hands_back "the player hands the unit back through its real input path" \
  "printf '0 PLAY\n100 BUTTONS 0 0 200\n400 BUTTONS 1 1 3200\n3700 BUTTONS 0 0 100\n5000 END\n' > '$W/hb1.txt' &&
   { '$W/mdj_player' --shots '$W' --sim '$W/hb1.raw' '$W/hb1.txt' $T3 > '$W/hb1.out' 2>&1; [ \$? = 42 ]; } &&
   grep -q 'toast: RELEASE: STOCK FIRMWARE' '$W/hb1.out' &&
   grep -q 'SHIFT+EJECT held 3 s' '$W/hb1.out' &&
   printf '0 PLAY\n100 BUTTONS 0 0 200\n400 BUTTONS 1 1 4500\n6000 END\n' > '$W/hb4.txt' &&
   '$W/mdj_player' --shots '$W' --sim '$W/hb4.raw' '$W/hb4.txt' $T3 > '$W/hb4.out' 2>&1 &&
   grep -q 'toast: RELEASE: STOCK FIRMWARE' '$W/hb4.out' &&
   ! grep -q handover '$W/hb4.out' &&
   printf '0 PLAY\n400 BUTTONS 1 1 3200\n3700 BUTTONS 0 0 100\n5000 END\n' > '$W/hb2.txt' &&
   '$W/mdj_player' --shots '$W' --sim '$W/hb2.raw' '$W/hb2.txt' $T3 > '$W/hb2.out' 2>&1 &&
   ! grep -q handover '$W/hb2.out' &&
   printf '0 PLAY\n100 BUTTONS 0 0 200\n400 BUTTONS 1 1 10500\n12000 END\n' > '$W/hb5.txt' &&
   { '$W/mdj_player' --shots '$W' --sim '$W/hb5.raw' '$W/hb5.txt' $T3 > '$W/hb5.out' 2>&1; [ \$? = 42 ]; } &&
   mkdir -p '$W/hstick' &&
   : > '$W/hstick/mdj_stock.txt' &&
   printf '0 PLAY\n1000 END\n' > '$W/hb3.txt' &&
   {
     '$W/mdj_player' --shots '$W' --sim '$W/hb3.raw' '$W/hb3.txt' --stick '$W/hstick' > '$W/hb3.out' 2>&1;
     [ \$? = 42 ];
   }"
chk player.bank_tap "a bare SHIFT tap flips the hot cue bank, the hand-back gesture never does" \
  "! grep -q 'buttons now drive' '$W/hb1.out' '$W/hb4.out' '$W/hb2.out' '$W/hb5.out' &&
   printf '0 PLAY\n100 BUTTONS 0 0 200\n400 BUTTONS 1 0 120\n600 BUTTONS 0 0 20\n1000 BUTTONS 1 0 2000\n3100 BUTTONS 0 0 20\n3500 END\n' > '$W/hb6.txt' &&
   '$W/mdj_player' --shots '$W' --sim '$W/hb6.raw' '$W/hb6.txt' --unit 0x05 $T3 > '$W/hb6.out' 2>&1 &&
   [ \$(grep -c 'buttons now drive' '$W/hb6.out') = 1 ] &&
   grep -q 'buttons now drive E-H' '$W/hb6.out' &&
   printf '0 PLAY\n400 BUTTONS 1 0 120\n600 BUTTONS 0 0 20\n1500 END\n' > '$W/hb7.txt' &&
   '$W/mdj_player' --shots '$W' --sim '$W/hb7.raw' '$W/hb7.txt' --unit 0x05 $T3 > '$W/hb7.out' 2>&1 &&
   ! grep -q 'buttons now drive' '$W/hb7.out' &&
   printf '0 PLAY\n100 BUTTONS 0 0 200\n400 BUTTONS 1 0 4\n404 BUTTONS 0 0 20\n1000 END\n' > '$W/hb8.txt' &&
   '$W/mdj_player' --shots '$W' --sim '$W/hb8.raw' '$W/hb8.txt' --unit 0x05 $T3 > '$W/hb8.out' 2>&1 &&
   ! grep -q 'buttons now drive' '$W/hb8.out' &&
   {
     '$W/mdj_player' --shots '$W' --sim '$W/hb1u.raw' '$W/hb1.txt' --unit 0x05 $T3 > '$W/hb1u.out' 2>&1;
     [ \$? = 42 ];
   } &&
   grep -q 'SHIFT+EJECT held 3 s' '$W/hb1u.out' &&
   ! grep -q 'buttons now drive' '$W/hb1u.out'"
chk slip.sim "SLIP PAUSE through the player" \
  "MDJ_SIM_TRACE=1 '$W/mdj_player' --shots '$W' --sim '$W/slip.raw' tests/testdata/sim_slip.txt $T3 > '$W/slip.out' 2>&1 &&
   python3 -I tests/slip_check.py '$W/slip.out'"
chk transport.sim "CUE held then PLAY, SLIP, KEYLOCK and early AUTO LOOPs through the player" \
  "MDJ_SIM_TRACE=1 '$W/mdj_player' --shots '$W' --sim '$W/transport.raw' tests/testdata/sim_transport.txt --unit 0x0d $T3 > '$W/transport.out' 2>&1 &&
   python3 -I tests/transport_check.py '$W/transport.out' '$W/transport.raw' '$W/ref.raw' > '$W/transport_check.out' &&
   grep -q '^PASSED' '$W/transport_check.out'"
chk transport.sim_all "transport_check.py ran all its checks on that session" \
  "[ \$(grep -c '^  ok' '$W/transport_check.out') = 14 ] && ! grep -q 'FAIL' '$W/transport_check.out'"
chk transport.sim_slip "the slip rules of test player 5 through the player" \
  "[ \$(grep -c '^  ok   CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a plain pause\\|^  ok   VINYL mode again, PLAY/PAUSE: the SLIP PAUSE as before\\|^  ok   CDJ mode, a plain pause, a 1-beat loop set on it\\|^  ok   SYNC to player 2 on a plain pause in CDJ mode, a 1-beat loop set on it, PLAY: in phase' '$W/transport_check.out') = 4 ]"
chk player.fails_fast "the device path stops at once, exit 43, when it cannot drive the hardware" \
  "mkdir -p '$W/dstick' '$W/emptysys' &&
   : > '$W/dtty0' &&
   {
     MDJ_SYSBLOCK='$W/emptysys' MDJ_NODEDIR='$W/dnodes' MDJ_HEARTBEAT='$W/dhb' timeout 20 '$W/mdj_player' --stick '$W/dstick' --keyb '$W/nokeyb' --vfd '$W/novfd' --fb '$W/nofb' --tty0 '$W/dtty0' --pcm '$W/nopcm' > '$W/dev43.out' 2>&1;
     [ \$? = 43 ];
   } &&
   grep -q 'exit 43: cannot drive this hardware: no framebuffer no control/input device ($W/nokeyb: No such file or directory) no audio device' '$W/dev43.out' &&
   [ ! -e '$W/dhb' ] &&
   ! grep -q '^console:' '$W/dev43.out' &&
   [ ! -s '$W/dtty0' ]"
chk player.single_open "the control devices are opened once each, and no NAND or memory device at all" \
  "bash tests/single_open_test.sh '$W/mdj_player' | kept | grep -q '^SINGLE-OPEN TEST PASSED'"
chk player.start_order "the device path's start, in order" \
  "python3 -I tests/devstart_test.py '$W/mdj_player' > '$W/devstart.out' 2>&1 &&
   grep -q '^DEVICE START TEST PASSED: 0 failure' '$W/devstart.out' ||
   { grep '^  FAIL' '$W/devstart.out'; false; }"
chk src.host "src_test: the WAV, AIFF and FLAC readers, exact seeks" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/src_test' tests/src_test.c $MAD -lm &&
   TMPDIR='$W' '$W/src_test' | kept | grep -q 'ALL SRC TESTS PASSED' &&
   '$W/src_test' tests/testdata/synth_src.flac tests/testdata/synth_src.wav tests/testdata/synth_src24.aiff tests/testdata/synth_src.wav tests/testdata/synth_src48.flac tests/testdata/synth_src.wav | kept | grep -q 'SRC PAIR TESTS PASSED'"
chk src.rate_cap "src_test: the sample-rate cap, the MP3 index sized to its frames" \
  "TMPDIR='$W' '$W/src_test' > '$W/src54.txt' &&
   grep -q 'ok   a 384 kHz WAV is refused' '$W/src54.txt' &&
   grep -q 'ok   a WAV whose rate field says 4 GHz' '$W/src54.txt' &&
   grep -q 'ok   a 192 kHz WAV plays' '$W/src54.txt' &&
   grep -q 'ok   VBR without a frame count: grown past the first estimate and trimmed' '$W/src54.txt' &&
   grep -q 'ok   every one of the 9214 offsets is right' '$W/src54.txt' &&
   grep -q 'ok   a seek to the very end (frame index == nframes)' '$W/src54.txt' &&
   grep -q 'ok   a Xing count of 0x7fffffff' '$W/src54.txt' &&
   [ \$(sed -n '/^\[rate cap\]/,/^\$/p' '$W/src54.txt' | grep -c '^  ok') = 19 ]"
chk src.asan "src_test under ASan+UBSan" \
  "for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/'\$(basename \$f .c).s54.o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/src_san' tests/src_test.c '$W/'*.s54.o -lm &&
   TMPDIR='$W' '$W/src_san' > '$W/srcsan.txt' 2>&1 &&
   grep -q 'ALL SRC TESTS PASSED' '$W/srcsan.txt'"
chk player.session2 "a second session: reverse, beat jump, loop sizes, settings kept" \
  "rm -f '$W/set.txt' &&
   MDJ_SIM_REF='$W/ref.raw' '$W/mdj_player' --sim '$W/simB.raw' tests/testdata/sim_session2.txt --shots '$W' --settings '$W/set.txt' $T3 2>&1 | kept | grep -q 'self-check ok' &&
   grep -q 'zoom=3' '$W/set.txt' &&
   grep -q 'autoloop=2' '$W/set.txt'"
chk cuewrite.sim "cue write-back: MEMORY, DELETE and a hot loop reach the analysis files" \
  "cp tests/testdata/synth_caseD.DAT '$W/c.DAT' &&
   cp tests/testdata/synth_caseD.EXT '$W/c.EXT' &&
   '$W/mdj_player' --sim '$W/simC.raw' tests/testdata/sim_cues.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/c.DAT' '$W/c.EXT' 2>&1 | kept | grep -q '2 cue write(s), 0 error(s)' &&
   [ \$(grep -ao PCOB '$W/c.DAT' | wc -l) = 2 ] &&
   [ \$(grep -ao PCO2 '$W/c.EXT' | wc -l) = 2 ]"
chk cuewrite.partial_list "a cue list the player holds only in part is not written back" \
  "cp tests/testdata/synth_caseD.DAT '$W/oc.DAT' &&
   cp tests/testdata/synth_caseD.EXT '$W/oc.EXT' &&
   '$W/cues_test' --overcap '$W/oc.DAT' '$W/oc.EXT' > '$W/oc.out' &&
   grep -q '^written: 40 entries' '$W/oc.out' &&
   cp '$W/oc.DAT' '$W/oc0.DAT' &&
   cp '$W/oc.EXT' '$W/oc0.EXT' &&
   '$W/mdj_player' --sim '$W/simOC.raw' tests/testdata/sim_cues.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/oc.DAT' '$W/oc.EXT' > '$W/simOC.txt' 2>&1 &&
   grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simOC.txt' &&
   grep -q '^cues: no cue write-back for this track: the player holds its cue list only in part (8 left out)' '$W/simOC.txt' &&
   grep -q 'toast: CUES NOT SAVED: LIST TOO BIG' '$W/simOC.txt' &&
   cmp -s '$W/oc.DAT' '$W/oc0.DAT' &&
   cmp -s '$W/oc.EXT' '$W/oc0.EXT'"
chk cuewrite.damaged "a damaged analysis file is not written back, and the toast says so" \
  "cp tests/testdata/synth_caseD.DAT '$W/nw.DAT' &&
   cp tests/testdata/synth_caseD.EXT '$W/nw.EXT' &&
   '$W/cues_test' --notwhole '$W/nw.EXT' > '$W/nw.out' &&
   grep -q '^damaged: ' '$W/nw.out' &&
   cp '$W/nw.DAT' '$W/nw0.DAT' &&
   cp '$W/nw.EXT' '$W/nw0.EXT' &&
   '$W/mdj_player' --sim '$W/simNW.raw' tests/testdata/sim_cues.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/nw.DAT' '$W/nw.EXT' > '$W/simNW.txt' 2>&1 &&
   grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simNW.txt' &&
   grep -q '^cues: no cue write-back for this track: the player holds its cue list only in part (1 left out; an ANLZ file has a tag that does not parse)' '$W/simNW.txt' &&
   grep -q 'toast: CUES NOT SAVED: FILE DAMAGED' '$W/simNW.txt' &&
   ! grep -q 'LIST TOO BIG' '$W/simNW.txt' &&
   cmp -s '$W/nw.DAT' '$W/nw0.DAT' &&
   cmp -s '$W/nw.EXT' '$W/nw0.EXT'"
chk cuewrite.cdj "a point stored beside those of a CDJ, which had saved over the player's own: all are there, and linked" \
  "'$W/cues_test' --cdj 0 '$W/cj.DAT' '$W/cj.EXT' > '$W/cj.out' &&
   '$W/mdj_player' --sim '$W/simCJ.raw' tests/testdata/sim_cuewrite_cdj.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/cj.DAT' '$W/cj.EXT' > '$W/simCJ.txt' 2>&1 &&
   grep -q '^cues: wrote 8 entries (DAT ok, EXT ok)' '$W/simCJ.txt' &&
   grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simCJ.txt' &&
   '$W/cues_test' --cdj 6 '$W/cj.DAT' '$W/cj.EXT' > '$W/cj6.out' &&
   says '$W/cj6.out' 'RIGHT: 6 memory points'"
chk cuewrite.hot_d_to_h "hot cues D to H that stand where a CDJ does not look for them go where it does, at the next save" \
  "'$W/cues_test' --hot old '$W/ch.DAT' '$W/ch.EXT' > '$W/ch.out' &&
   '$W/mdj_player' --sim '$W/simCH.raw' tests/testdata/sim_cuewrite_hot.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/ch.DAT' '$W/ch.EXT' > '$W/simCH.txt' 2>&1 &&
   grep -q '^cues: wrote 8 entries (DAT ok, EXT ok)' '$W/simCH.txt' &&
   grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simCH.txt' &&
   '$W/cues_test' --hot ABC '$W/ch.DAT' '$W/ch.EXT' > '$W/ch3.out' &&
   says '$W/ch3.out' 'RIGHT: ABC in the .DAT, DEFGH in the .EXT'"
chk cuewrite.no_ext "a track without an .EXT keeps its hot cues D to H in the .DAT" \
  "rm -f '$W/cn.EXT' &&
   '$W/cues_test' --hot alone '$W/cn.DAT' '$W/cn.EXT' > '$W/cn.out' &&
   '$W/mdj_player' --sim '$W/simCN.raw' tests/testdata/sim_cuewrite_hot.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/cn.DAT' '$W/cn.EXT' > '$W/simCN.txt' 2>&1 &&
   grep -q '^cues: wrote 8 entries (DAT ok, EXT absent)' '$W/simCN.txt' &&
   grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simCN.txt' &&
   [ ! -e '$W/cn.EXT' ] &&
   '$W/cues_test' --hot ABCDEFGH '$W/cn.DAT' '$W/cn.EXT' > '$W/cn8.out' &&
   says '$W/cn8.out' 'RIGHT: ABCDEFGH in the .DAT, and no .EXT'"
chk cuewrite.heals "old cue lists that a CDJ does not read are put right as the track is loaded, once, and not with write-back off" \
  "'$W/cues_test' --cdj 0 '$W/hc.DAT' '$W/hc.EXT' > '$W/hc.out' &&
   '$W/cues_test' --hot old '$W/hh.DAT' '$W/hh.EXT' >> '$W/hc.out' &&
   '$W/cues_test' --cdj gone '$W/hg.DAT' '$W/hg.EXT' >> '$W/hc.out' &&
   for t in hc hh hg; do
     for x in DAT EXT; do cp \"$W/\$t.\$x\" \"$W/\$t.0.\$x\"; done;
     '$W/mdj_player' --sim '$W/simHL.raw' tests/testdata/sim_cuewrite_load.txt --shots '$W' --track tests/testdata/synth_caseD_lame.mp3 \"$W/\$t.DAT\" \"$W/\$t.EXT\" > \"$W/sim_\$t.0\" 2>&1 &&
     ! grep -q 'to be put right' \"$W/sim_\$t.0\" &&
     cmp -s \"$W/\$t.DAT\" \"$W/\$t.0.DAT\" &&
     cmp -s \"$W/\$t.EXT\" \"$W/\$t.0.EXT\" &&
     '$W/mdj_player' --sim '$W/simHL.raw' tests/testdata/sim_cuewrite_load.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 \"$W/\$t.DAT\" \"$W/\$t.EXT\" > \"$W/sim_\$t.1\" 2>&1 &&
     grep -q '^cues: .* its lists are to be put right\$' \"$W/sim_\$t.1\" &&
     grep -q 'sim: 1 cue write(s), 0 error(s)' \"$W/sim_\$t.1\" &&
     { [ \$t != hc ] || cmp -s '$W/hc.EXT' '$W/hc.0.EXT'; } &&
     for x in DAT EXT; do cp \"$W/\$t.\$x\" \"$W/\$t.1.\$x\"; done &&
     '$W/mdj_player' --sim '$W/simHL.raw' tests/testdata/sim_cuewrite_load.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 \"$W/\$t.DAT\" \"$W/\$t.EXT\" > \"$W/sim_\$t.2\" 2>&1 &&
     ! grep -q 'to be put right' \"$W/sim_\$t.2\" &&
     grep -q 'sim: 0 cue write(s), 0 error(s)' \"$W/sim_\$t.2\" &&
     cmp -s \"$W/\$t.DAT\" \"$W/\$t.1.DAT\" &&
     cmp -s \"$W/\$t.EXT\" \"$W/\$t.1.EXT\" ||
     exit 1;
   done;
   '$W/cues_test' --cdj 5 '$W/hc.DAT' '$W/hc.EXT' > '$W/hc5.out' &&
   says '$W/hc5.out' 'RIGHT: 5 memory points' &&
   '$W/cues_test' --cdj 5 '$W/hg.DAT' '$W/hg.EXT' > '$W/hg5.out' &&
   says '$W/hg5.out' 'RIGHT: 5 memory points' &&
   '$W/cues_test' --hot ABC '$W/hh.DAT' '$W/hh.EXT' > '$W/hh3.out' &&
   says '$W/hh3.out' 'RIGHT: ABC in the .DAT, DEFGH in the .EXT' &&
   '$W/cues_test' --hot old500 '$W/hl.DAT' '$W/hl.EXT' > '$W/hl.out' &&
   for x in DAT EXT; do cp \"$W/hl.\$x\" \"$W/hl.0.\$x\"; done &&
   '$W/mdj_player' --sim '$W/simHL.raw' tests/testdata/sim_cuewrite_load.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/hl.DAT' '$W/hl.EXT' > '$W/sim_hl' 2>&1 &&
   ! grep -q 'to be put right' '$W/sim_hl' &&
   cmp -s '$W/hl.DAT' '$W/hl.0.DAT' &&
   cmp -s '$W/hl.EXT' '$W/hl.0.EXT'"
chk cuewrite.heals_quietly "where that fails nothing of it is on the screen; that a cue of the DJ's is not saved then is" \
  "rm -rf '$W/hf.DAT.tmp' &&
   '$W/cues_test' --cdj 0 '$W/hf.DAT' '$W/hf.EXT' > '$W/hf.out' &&
   cp '$W/hf.DAT' '$W/hf.0.DAT' &&
   cp '$W/hf.EXT' '$W/hf.0.EXT' &&
   mkdir '$W/hf.DAT.tmp' &&
   '$W/mdj_player' --sim '$W/simHL.raw' tests/testdata/sim_cuewrite_load_fails.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/hf.DAT' '$W/hf.EXT' > '$W/simHF.txt' 2>&1 &&
   grep -q '^cues: .* its lists are to be put right\$' '$W/simHF.txt' &&
   [ \"\$(sed -n 's/^cues: write failed 3 times in a row .*: \([a-z -]*\) until the stick is re-inserted\$/\1/p' '$W/simHF.txt' | tr '\n' ';')\" = 'old lists stay as they are;cue write-back off;' ] &&
   grep -q 'sim: 0 cue write(s), 6 error(s)' '$W/simHF.txt' &&
   grep '^toast: ' '$W/simHF.txt' > '$W/hf.toasts' &&
   [ \$(wc -l < '$W/hf.toasts') = 1 ] &&
   says '$W/hf.toasts' 'toast: USB WRITE ERROR: CUES NOT SAVED' &&
   cmp -s '$W/hf.DAT' '$W/hf.0.DAT' &&
   cmp -s '$W/hf.EXT' '$W/hf.0.EXT' &&
   rm -rf '$W/hq' &&
   python3 -I tests/synth_stick.py '$W/hq' > /dev/null &&
   for d in '$W/hq/PIONEER/USBANLZ'/*/*; do
     cp '$W/hf.0.DAT' \"\$d/ANLZ0000.DAT\" &&
     cp '$W/hf.0.EXT' \"\$d/ANLZ0000.EXT\" ||
     exit 1;
   done;
   '$W/mdj_player' --sim /dev/null tests/testdata/sim_cuewrite_load_readonly.txt --shots '$W/hq' --save-cues --stick '$W/hq' > '$W/simHQ.txt' 2>&1 &&
   grep -q '^cues: .* its lists are to be put right\$' '$W/simHQ.txt' &&
   [ \$(grep -c '^cues: not written: cue write-back is off\$' '$W/simHQ.txt') = 3 ] &&
   [ \$(grep -c '^toast: CUES NOT SAVED' '$W/simHQ.txt') = 1 ] &&
   grep -q '^toast: CUES NOT SAVED: WRITE-BACK OFF\$' '$W/simHQ.txt' &&
   grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simHQ.txt' &&
   for d in '$W/hq/PIONEER/USBANLZ'/*/*; do
     cmp -s '$W/hf.0.DAT' \"\$d/ANLZ0000.DAT\" &&
     cmp -s '$W/hf.0.EXT' \"\$d/ANLZ0000.EXT\" ||
     exit 1;
   done"
chk cuewrite.heals_alone "a stick that has no room for it: the DJ's own cue on the next track is saved all the same" \
  "rm -rf '$W/ha' &&
   python3 -I tests/synth_stick.py '$W/ha' > /dev/null &&
   '$W/cues_test' --hot old '$W/ha0.DAT' '$W/ha0.EXT' > '$W/ha.out' &&
   for d in '$W/ha/PIONEER/USBANLZ'/*/*; do
     cp '$W/ha0.DAT' \"\$d/ANLZ0000.DAT\" &&
     cp '$W/ha0.EXT' \"\$d/ANLZ0000.EXT\" ||
     exit 1;
   done;
   for d in '$W/ha/PIONEER/USBANLZ'/*/*00C; do '$W/cues_test' --hot old100 \"\$d/ANLZ0000.DAT\" \"\$d/ANLZ0000.EXT\"; done >> '$W/ha.out' &&
   cp -a '$W/ha/PIONEER' '$W/ha.was' &&
   (
     trap '' XFSZ;
     ulimit -f 64;
     exec '$W/mdj_player' --sim /dev/null tests/testdata/sim_cuewrite_load_alone.txt --shots '$W' --save-cues --stick '$W/ha' ) > '$W/simHA.txt' 2>&1 &&
   grep -q '^cues: write failed 3 times in a row (DAT 0, EXT -1: File too large; neither file written): old lists stay as they are until the stick is re-inserted\$' '$W/simHA.txt' &&
   [ \"\$(grep -E '^(sim: (LOAD|USB|hot cue) |cues: wrote 8 entries .DAT ok, EXT ok.\$)' '$W/simHA.txt' | sed -E 's/^sim: LOAD.*: ok/L/;s/^sim: hot.*/H/;s/^sim: USB.*/U/;s/^cues: wrote.*/W/' | tr -d '\n')\" = LLHHWUULW ] &&
   grep -q 'sim: 2 cue write(s), 3 error(s)' '$W/simHA.txt' &&
   ! grep -q '^toast: .*NOT SAVED' '$W/simHA.txt' &&
   [ \"\$(diff -rq '$W/ha.was' '$W/ha/PIONEER' | grep -c 'A00[34]/ANLZ0000[.]... and .* differ\$')\" = 4 ] &&
   [ \$(diff -rq '$W/ha.was' '$W/ha/PIONEER' | wc -l) = 4 ]"
chk cuewrite.heals_waits "that waits until the decoder has filled its window, and is left out as the track leaves the deck" \
  "rm -rf '$W/hw' &&
   python3 -I tests/synth_stick.py '$W/hw' --long 90 > /dev/null &&
   '$W/cues_test' --cdj 0 '$W/hw0.DAT' '$W/hw0.EXT' > '$W/hw.out' &&
   for d in '$W/hw/PIONEER/USBANLZ'/*/*; do
     cp '$W/hw0.DAT' \"\$d/ANLZ0000.DAT\" &&
     cp '$W/hw0.EXT' \"\$d/ANLZ0000.EXT\" ||
     exit 1;
   done;
   '$W/mdj_player' --sim '$W/simHW.raw' tests/testdata/sim_cuewrite_load_waits.txt --shots '$W' --save-cues --stick '$W/hw' > '$W/simHW.txt' 2>&1 &&
   [ \"\$(grep -E '^(sim: LOAD|sim: leds|cues: wrote) ' '$W/simHW.txt' | sed -E 's/^sim: LOAD.*: ok/L/;s/^sim: leds.*/M/;s/^cues: wrote.*/W/' | tr -d '\n')\" = LLMWLWM ] &&
   grep -q 'sim: 2 cue write(s), 0 error(s)' '$W/simHW.txt' &&
   n=0 &&
   for d in '$W/hw/PIONEER/USBANLZ'/*/*; do cmp -s '$W/hw0.DAT' \"\$d/ANLZ0000.DAT\" || n=\$((n + 1)); done &&
   [ \$n = 1 ]"
chk cuewrite.same_file "a DAT and an EXT path that name one file get no write-back" \
  "cp tests/testdata/synth_caseD.DAT '$W/same.dat' &&
   cp '$W/same.dat' '$W/same0.dat' &&
   '$W/mdj_player' --sim '$W/simS5.raw' tests/testdata/sim_cues.txt --shots '$W' --save-cues --track tests/testdata/synth_caseD_lame.mp3 '$W/same.dat' '$W/same.dat' > '$W/simS5.txt' 2>&1 &&
   grep -q 'the DAT and EXT name one file' '$W/simS5.txt' &&
   grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS5.txt' &&
   grep -q 'toast: CUES NOT SAVED: FILE DAMAGED' '$W/simS5.txt' &&
   cmp -s '$W/same.dat' '$W/same0.dat'"
chk jog.sim "the jog display in the player: frames written, the audio unchanged" \
  "'$W/mdj_player' --sim '$W/simJ.raw' tests/testdata/sim_session.txt --shots '$W' --jog '$W/jog_frames.bin' 0x01 $T3 2>&1 | kept | grep -q 'jog display [1-9][0-9]* frame(s) written, 0 error' &&
   cmp -s '$W/simJ.raw' '$W/sim.raw' &&
   [ \$(( \$(stat -c %s '$W/jog_frames.bin') % 8 )) = 0 ]"
chk mdj500.sim "the MDJ-500 profile in the player" \
  "for u in 0x15 0x11; do
     '$W/mdj_player' --sim '$W/sim500.raw' tests/testdata/sim_mdj500.txt --shots '$W' --unit \$u --jog '$W/jog500.bin' \$u $T3 2>&1 | kept | grep -q 'HOT 5 ignored, this unit has 4 pads' &&
     [ \$(stat -c %s '$W/jog500.bin') = 0 ] &&
     [ -s '$W/mdj500_deck.ppm' ] ||
     exit 1;
   done"
chk cues.asan "cues_test under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/cues_san' tests/cues_test.c -lm &&
   '$W/cues_san' '$W/cues' '$DAT' '$EXT' > '$W/cues_san.out' 2>&1 &&
   grep -q '^PASSED' '$W/cues_san.out'"
# needs: player.host
chk player.asan "the player under ASan+UBSan" \
  "for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/'\$(basename \$f .c).o ||
     exit 1;
   done;
   gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/player_san' src/mdj_player.c \$(for o in $MADO; do printf '%s ' '$W/'\$o.o; done) -lpthread -lm &&
   MDJ_SIM_REF='$W/ref.raw' ASAN_OPTIONS=detect_leaks=0 '$W/player_san' --sim '$W/sim2.raw' tests/testdata/sim_session.txt --shots '$W' $T3 2>&1 | kept | grep -q 'self-check ok'"
# needs: player.asan
chk deck.asan "the deck and the stream under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc -o '$W/deck_san' tests/deck_test.c -lm &&
   CUE_EXT='$EXT' ASAN_OPTIONS=detect_leaks=0 '$W/deck_san' | kept | grep -q PASSED &&
   gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/stream_san' tests/stream_test.c \$(for o in $MADO; do printf '%s ' '$W/'\$o.o; done) -lm &&
   ASAN_OPTIONS=detect_leaks=0 '$W/stream_san' tests/testdata/synth_caseD_lame.mp3 8 3 | kept | grep -q PASSED"
chk mysetting.host "mysetting_test: rekordbox's My Settings files read and written byte for byte" \
  "gcc -O2 -std=gnu11 -Isrc -o '$W/mysetting_test' tests/mysetting_test.c &&
   (cd tests &&
   '$W/mysetting_test') | kept | grep -q '^PASSED'"
cd "$ROOT"

section "6. real rekordbox export (MDJ_REAL=dir with the three tracks' .mp3/.DAT/.EXT/.2EX as tests/real_dir.py lays them out, \
found by tests/real_tracks.py: A, B and C, the export's rows 134, 522 and 78; a46[_m].jpg, a179[_m].jpg, stick/)"
if [ -n "${MDJ_REAL:-}" ] && [ -n "$RB" ]; then
  RL="$(readlink -f "$MDJ_REAL")"
  cd player
  chk axis.real "the player's MP3 time axis is rekordbox's on the three real tracks" \
    "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/axis_test' tests/axis_test.c $MAD -lm &&
     '$W/axis_test' '$RA.mp3' '$RA.EXT' '$RC.mp3' '$RC.EXT' '$RB.mp3' '$RB.EXT' | kept | grep -q PASSED"
  chk mp3seek.real "random seeks are bit-exact on the three real tracks" \
    "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mp3seek_test' tests/mp3seek_test.c $MAD -lm &&
     '$W/mp3seek_test' '$RB.mp3' '$RC.mp3' '$RA.mp3' | kept | grep -q PASSED"
  chk stream.real "stream_test on the real VBR track" \
    "'$W/stream_test' '$RB.mp3' 12 4 | kept | grep -q PASSED"
  chk player.real "a real session checks itself on the real VBR track" \
    "'$W/mp3dump' '$RB.mp3' '$W/tb.ref.raw' &&
     MDJ_SIM_REF='$W/tb.ref.raw' '$W/mdj_player' --sim '$W/simR.raw' tests/testdata/sim_real.txt --shots '$W' --track '$RB.mp3' '$RB.DAT' '$RB.EXT' > '$W/simR.txt' 2>&1 &&
     grep -q 'self-check ok' '$W/simR.txt' &&
     [ \$(grep -o '[0-9]* window underruns' '$W/simR.txt' | cut -d' ' -f1) -le 2 ] &&
     grep -q ', 0 held by the silent stop' '$W/simR.txt'"
  chk ui.three_band "ui_test: the 3-band waveform from the real .2EX" \
    "X2EX='$RA.2EX' WAVE=1 '$W/ui_test' '$RA.EXT' '$RA.DAT' '$PDB' '$W/deck3.ppm' '$W/b3.ppm' | kept | grep -q '3-band waveform .*loaded (62671 entries, PWVC 100/102/100)' &&
     ! cmp -s '$W/deck3.ppm' '$W/deck.ppm'"
  chk cues.real "cues_test on the three real tracks: every cue run rewritten byte for byte" \
    "mkdir -p '$W/cues3' &&
     '$W/cues_test' '$W/cues3' '$RA.DAT' '$RA.EXT' '$RC.DAT' '$RC.EXT' '$RB.DAT' '$RB.EXT' > '$W/cues3.txt' &&
     grep -q '^PASSED' '$W/cues3.txt' &&
     [ \$(grep -c '^  ok   cue run byte-identical' '$W/cues3.txt') = 6 ]"
  if [ -f "$RL/stick/PIONEER/rekordbox/export.pdb" ]; then
    chk library.sim "tracks loaded by their rows on the stick's layout" \
      "cp -a '$RL/stick' '$W/stick' &&
       '$W/mdj_player' --sim '$W/simLib.raw' tests/testdata/sim_library.txt --shots '$W' --stick '$W/stick' > '$W/simLib.txt' 2>&1 &&
       grep -q \"LOAD 522 -> '\$B_TITLE' / '\$B_ARTIST' (artwork yes): ok\" '$W/simLib.txt' &&
       grep -q \"LOAD 134 -> '\$A_TITLE' / '\$A_ARTIST' (artwork yes): ok\" '$W/simLib.txt' &&
       grep -q '[01] window underruns' '$W/simLib.txt' &&
       grep -q ', 0 held by the silent stop' '$W/simLib.txt'"
    chk library.no_playlists "an export with tracks and no playlists, under ASan+UBSan" \
      "rm -rf '$W/stickNP' &&
       cp -a '$RL/stick' '$W/stickNP' &&
       TMPDIR='$W' '$W/lib_test' '$RL/stick/PIONEER/rekordbox/export.pdb' --no-playlists '$W/stickNP/PIONEER/rekordbox/export.pdb' | kept | grep -q '^PASSED' &&
       '$W/player_san' --sim '$W/simNP.raw' tests/testdata/sim_noplaylists.txt --shots '$W' --stick '$W/stickNP' > '$W/simNP.out' 2>&1 &&
       grep -q \"^library: \$LIB_TRACKS tracks, 0 playlists\" '$W/simNP.out' &&
       [ \$(grep -c '^sim: OPEN -> no playlist there' '$W/simNP.out') = 2 ] &&
       grep -q \"^sim: LOAD 134 -> '\$A_TITLE' / '\$A_ARTIST' (artwork yes): ok\" '$W/simNP.out'"
    chk settings.stick "the settings persist on the stick, and MDJ_READONLY blocks their write" \
      "grep -q '^wave=0' '$W/stick/MDJ/mdj_settings.txt' &&
       grep -q 'settings: .*(40 keys)' <('$W/mdj_player' --shots '$W' --sim '$W/simLib2.raw' tests/testdata/sim_library.txt --stick '$W/stick' 2>&1) &&
       touch '$W/stick/MDJ_READONLY' &&
       rm -f '$W/stick/MDJ/mdj_settings.txt' &&
       '$W/mdj_player' --shots '$W' --sim '$W/simLib3.raw' tests/testdata/sim_library.txt --stick '$W/stick' >/dev/null 2>&1 &&
       [ ! -e '$W/stick/MDJ/mdj_settings.txt' ]"
    chk bank.sim "the hot cue bank as an MDJ-900 on the stick's layout" \
      "'$W/mdj_player' --sim '$W/simBank.raw' tests/testdata/sim_bank.txt --shots '$W' --stick '$W/stick' --unit 0x05 --settings '$W/bank.txt' > '$W/bank.log' 2>&1 &&
       grep -q 'HOT 5 ignored, this unit has 4 pads' '$W/bank.log' &&
       [ \$(grep -c 'buttons now drive' '$W/bank.log') = 2 ] &&
       [ \"\$(grep 'buttons now drive' '$W/bank.log' | head -1 | grep -o '[AE]-[DH]')\" = E-H ] &&
       [ \"\$(grep 'buttons now drive' '$W/bank.log' | tail -1 | grep -o '[AE]-[DH]')\" = A-D ] &&
       grep -q 'hot cue E set (button 1, bank E-H)' '$W/bank.log' &&
       grep -q 'hot cue F set (button 2, bank E-H)' '$W/bank.log' &&
       [ -s '$W/bank_ad.ppm' ] &&
       [ -s '$W/bank_eh.ppm' ] &&
       [ -s '$W/bank_back.ppm' ] &&
       ! cmp -s '$W/bank_ad.ppm' '$W/bank_eh.ppm'"
    chk mysettings.sim "rekordbox's My Settings load from the stick, and the player's settings are what they say" \
      "rm -rf '$W/stick/MDJ' '$W/stick/MDJ_READONLY' &&
       mkdir -p '$W/stick/PIONEER' &&
       cp tests/testdata/mysetting/PIONEER/*.DAT '$W/stick/PIONEER/' &&
       '$W/mdj_player' --sim '$W/simMS.raw' tests/testdata/sim_mysettings.txt --shots '$W' --stick '$W/stick' > '$W/simMS.txt' 2>&1 &&
       grep -q 'my settings: loaded rekordbox 0.001 (files 3/3) (not known before)' '$W/simMS.txt' &&
       grep -q 'auto cue: first sound at 0.208 s (level MEMORY)' '$W/simMS.txt' &&
       grep -q '(requested)' '$W/simMS.txt' &&
       cmp -s '$W/stick/PIONEER/MYSETTING.DAT' tests/testdata/mysetting/PIONEER/MYSETTING.DAT &&
       cmp -s '$W/stick/PIONEER/MYSETTING2.DAT' tests/testdata/mysetting/PIONEER/MYSETTING2.DAT &&
       cmp -s '$W/stick/PIONEER/DEVSETTING.DAT' tests/testdata/mysetting/PIONEER/DEVSETTING.DAT &&
       cmp -s '$W/stick/MDJ/mdj_settings.txt' tests/testdata/settings/mysettings.txt &&
       grep -q '0 window underruns' '$W/simMS.txt' &&
       grep -q ', 0 held by the silent stop' '$W/simMS.txt'"
    chk beatsync.sim "a BEAT SYNC session over Pro DJ Link" \
      "rm -rf '$W/stickS' &&
       cp -a '$RL/stick' '$W/stickS' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simSync.raw' tests/testdata/sim_sync.txt --shots '$W' --stick '$W/stickS' > '$W/sync.out' 2>&1 &&
       python3 -I tests/sync_check.py '$W/sync.out'"
    chk beats.in_loops "our beat packets inside loops" \
      "rm -rf '$W/stickLB' &&
       cp -a '$RL/stick' '$W/stickLB' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simLB.raw' tests/testdata/sim_loopbeats.txt --shots '$W' --stick '$W/stickLB' > '$W/loopbeats.out' 2>&1 &&
       python3 -I tests/loopbeat_check.py '$W/loopbeats.out'"
    chk beats.loop_pull "a loop pulls the playhead onto its in-point, and the beat there is sent" \
      "rm -rf '$W/stickLP' &&
       cp -a '$RL/stick' '$W/stickLP' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simLP.raw' tests/testdata/sim_looppull.txt --shots '$W' --stick '$W/stickLP' > '$W/looppull.out' 2>&1 &&
       {
         python3 -I tests/looppull_check.py '$W/looppull.out' > '$W/looppull_check.out' ||
         { cat '$W/looppull_check.out'; false; };
       } &&
       grep -q '^loop pull check: 2 pulls ' '$W/looppull_check.out'"
    chk beats.stalls "a main loop that stalls loses no beat unsaid" \
      "rm -rf '$W/stickST' &&
       cp -a '$RL/stick' '$W/stickST' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simST.raw' tests/testdata/sim_stalls.txt --shots '$W' --stick '$W/stickST' > '$W/stalls.out' 2>&1 &&
       python3 -I tests/stall_check.py '$W/stalls.out' tests/testdata/sim_stalls.txt"
    chk beats.stalls_say "each superseded beat says why" \
      "awk '/^sim: beat -?[0-9]+ superseded unsent: /{ if(want!=\"\") bad=1; want=\$3; next } want!=\"\"{ if(index(\$0,\"sim: superseded beat \" want \": last posted \")==1 && \$0 ~ / us before this pass, the pass before -?[0-9]+ us before; timed by the output clock\$/) n++; else bad=1; want=\"\" } END{ print n+0; exit (bad||want!=\"\"||n<6) }' '$W/stalls.out'"
    chk beats.stalls_loops "the same stalls inside loops" \
      "rm -rf '$W/stickSL' &&
       cp -a '$RL/stick' '$W/stickSL' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simSL.raw' tests/testdata/sim_stalls_loop.txt --shots '$W' --stick '$W/stickSL' > '$W/stalls_loop.out' 2>&1 &&
       python3 -I tests/stall_check.py '$W/stalls_loop.out' tests/testdata/sim_stalls_loop.txt"
    chk beats.stall_rate "a stall with a rate change inside its window" \
      "for r in 1 2; do
         rm -rf '$W/stickRT' &&
         cp -a '$RL/stick' '$W/stickRT' &&
         MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simRT.raw' tests/testdata/sim_stalls_rate\$r.txt --shots '$W' --stick '$W/stickRT' > '$W'/rate\$r.out 2>&1 &&
         python3 -I tests/stall_check.py --rate '$W'/rate\$r.out tests/testdata/sim_stalls_rate\$r.txt &&
         awk '/^sim: block / { t=\$3*1000/44100; if (t>=2728 && t<=2786 && (\$9<64880 || \$9>66192)) n++ } END { exit n>0?0:1 }' '$W'/rate\$r.out ||
         exit 1;
       done"
    chk beats.trim_3000 "a sync_trim_us of 3000: each beat goes when it is heard, the trim included" \
      "printf 'sync_trim_us=3000\n' > '$W/trim3.txt' &&
       rm -rf '$W/stickTR' &&
       cp -a '$RL/stick' '$W/stickTR' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simTR.raw' tests/testdata/sim_trim.txt --shots '$W' --stick '$W/stickTR' --settings '$W/trim3.txt' > '$W/trim3.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trim3.out' tests/testdata/sim_trim.txt"
    chk beats.trim_8000 "the same at a sync_trim_us of 8000" \
      "printf 'sync_trim_us=8000\n' > '$W/trim8.txt' &&
       rm -rf '$W/stickTR' &&
       cp -a '$RL/stick' '$W/stickTR' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simTR8.raw' tests/testdata/sim_trim.txt --shots '$W' --stick '$W/stickTR' --settings '$W/trim8.txt' > '$W/trim8.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trim8.out' tests/testdata/sim_trim.txt --moved 5"
    chk beats.key_steps_3000 "key steps aimed at beats, sync_trim_us 3000" \
      "printf 'sync_trim_us=3000\n' > '$W/trimKS.txt' &&
       rm -rf '$W/stickKS' &&
       cp -a '$RL/stick' '$W/stickKS' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 MDJ_SIM_PERIOD=96 '$W/mdj_player' --sim '$W/simKS.raw' tests/testdata/sim_kssteps.txt --shots '$W' --stick '$W/stickKS' --settings '$W/trimKS.txt' > '$W/trimKS.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trimKS.out' tests/testdata/sim_kssteps.txt --seams 0 --unjudged 15"
    chk beats.key_steps_20000 "key steps aimed at beats, sync_trim_us 20000" \
      "printf 'sync_trim_us=20000\n' > '$W/trimKS2.txt' &&
       rm -rf '$W/stickKS2' &&
       cp -a '$RL/stick' '$W/stickKS2' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 MDJ_SIM_PERIOD=96 '$W/mdj_player' --sim '$W/simKS2.raw' tests/testdata/sim_kssteps.txt --shots '$W' --stick '$W/stickKS2' --settings '$W/trimKS2.txt' > '$W/trimKS2.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trimKS2.out' tests/testdata/sim_kssteps.txt --seams 0 --unjudged 15 &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simKS3.raw' tests/testdata/sim_kssteps.txt --shots '$W' --stick '$W/stickKS2' --settings '$W/trimKS2.txt' > '$W/trimKS3.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trimKS3.out' tests/testdata/sim_kssteps.txt --seams 0"
    chk beats.tempo_steps "master tempo on, the fader stepping 0 and +8 %" \
      "printf 'sync_trim_us=20000\n' > '$W/trimMP.txt' &&
       rm -rf '$W/stickMP' &&
       cp -a '$RL/stick' '$W/stickMP' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 MDJ_SIM_PERIOD=96 '$W/mdj_player' --sim '$W/simMP.raw' tests/testdata/sim_mtpitch8.txt --shots '$W' --stick '$W/stickMP' --settings '$W/trimMP.txt' > '$W/trimMP.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/trimMP.out' tests/testdata/sim_mtpitch8.txt --seams 0"
    chk beats.key_steps_mt_off "master tempo off, the key shifted" \
      "printf 'sync_trim_us=20000\n' > '$W/trimKM.txt' &&
       rm -rf '$W/stickKM' &&
       cp -a '$RL/stick' '$W/stickKM' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simKM.raw' tests/testdata/sim_ksmtoff.txt --shots '$W' --stick '$W/stickKM' --settings '$W/trimKM.txt' > '$W/ksmtoff.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/ksmtoff.out' tests/testdata/sim_ksmtoff.txt --seams 0 --early 1"
    chk beats.seams "seams of the output clock with the trim at its limit" \
      "printf 'sync_trim_us=20000\n' > '$W/trim20.txt' &&
       rm -rf '$W/stickSM' &&
       cp -a '$RL/stick' '$W/stickSM' &&
       MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simSM.raw' tests/testdata/sim_seams.txt --shots '$W' --stick '$W/stickSM' --settings '$W/trim20.txt' > '$W/seams.out' 2>&1 &&
       python3 -I tests/stall_check.py --trim '$W/seams.out' tests/testdata/sim_seams.txt --seams 55"
    chk beatsync.trim_limit "the BEAT SYNC session with the trim at its limit" \
      "printf 'sync_trim_us=20000\n' > '$W/sync20.txt' &&
       rm -rf '$W/stickS20' &&
       cp -a '$RL/stick' '$W/stickS20' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simSync20.raw' tests/testdata/sim_sync.txt --shots '$W' --stick '$W/stickS20' --settings '$W/sync20.txt' > '$W/sync20.out' 2>&1 &&
       python3 -I tests/sync_check.py '$W/sync20.out'"
    chk beats.claim "the beat thread between the main loop's decision and its post" \
      "rm -rf '$W/stickCL' &&
       cp -a '$RL/stick' '$W/stickCL' &&
       MDJ_SIM_PERIOD=96 MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simCL.raw' tests/testdata/sim_claim.txt --shots '$W' --stick '$W/stickCL' > '$W/claim.out' 2>&1 &&
       python3 -I tests/stall_check.py --claim '$W/claim.out' tests/testdata/sim_claim.txt"
    chk beatsync.stalls "the phase control under the same stalls" \
      "rm -rf '$W/stickSS' &&
       cp -a '$RL/stick' '$W/stickSS' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simSS.raw' tests/testdata/sim_stalls_sync.txt --shots '$W' --stick '$W/stickSS' > '$W/stalls_sync.out' 2>&1 &&
       python3 -I tests/stall_check.py --sync '$W/stalls_sync.out'"
    chk ladder.sim "the buttons as ladders in the player" \
      "rm -rf '$W/stickLD' &&
       cp -a '$RL/stick' '$W/stickLD' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simLD.raw' tests/testdata/sim_ladder.txt --shots '$W' --save-cues --unit 0x05 --stick '$W/stickLD' > '$W/ladder.out' 2>&1 &&
       [ \"\$(grep '^sim: key ' '$W/ladder.out' | tr '\n' '|')\" = 'sim: key HOT1 down|sim: key HOT1 up|sim: key HOT4 down|sim: key HOT4 up|' ] &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/ladder.out'"
    chk keymap.sim "MDJ_KEYMAP.txt in the player" \
      "rm -rf '$W/stickKM' &&
       cp -a '$RL/stick' '$W/stickKM' &&
       printf '\357\273\277CUE=B0:0\r\nLOOP_IN=-\t# not on this unit\r\nHOT2=B0:0x72b\r\nLED_SLIP=29\r\nLED_SYNC=99\r\n' > '$W/stickKM/MDJ_KEYMAP.txt' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simKM.raw' tests/testdata/sim_keymap.txt --shots '$W' --unit 0x05 --stick '$W/stickKM' > '$W/keymap.out' 2>&1 &&
       [ \"\$(grep '^sim: key ' '$W/keymap.out' | tr '\n' '|')\" = 'sim: key CUE down|sim: key CUE up|sim: key HOT1 down|sim: key HOT1 up|' ] &&
       grep -qx 'keymap overrides: 3' '$W/keymap.out' &&
       grep -qx 'keymap: MDJ_KEYMAP.txt line 3 ignored (a value the player does not read): HOT2=B0:0x72b' '$W/keymap.out' &&
       grep -qx 'keymap: MDJ_KEYMAP.txt line 5 ignored (a value the player does not read): LED_SYNC=99' '$W/keymap.out' &&
       [ \$(grep -c 'MDJ_KEYMAP.txt line' '$W/keymap.out') = 2 ]"
    chk keymap.rotate "ROTATE= in MDJ_KEYMAP.txt" \
      "rm -rf '$W/stickRT' &&
       cp -a '$RL/stick' '$W/stickRT' &&
       printf 'ROTATE = 180\r\nROTATE=90\r\nROTATE=180x\r\n' > '$W/stickRT/MDJ_KEYMAP.txt' &&
       '$W/mdj_player' --sim '$W/simRT.raw' tests/testdata/sim_keymap.txt --shots '$W' --unit 0x0d --stick '$W/stickRT' > '$W/rotate.out' 2>&1 &&
       grep -qx 'keymap overrides: 1' '$W/rotate.out' &&
       grep -qx 'keymap: MDJ_KEYMAP.txt line 2 ignored (a value the player does not read): ROTATE=90' '$W/rotate.out' &&
       grep -qx 'keymap: MDJ_KEYMAP.txt line 3 ignored (a value the player does not read): ROTATE=180x' '$W/rotate.out' &&
       [ \$(grep -c 'MDJ_KEYMAP.txt line' '$W/rotate.out') = 2 ]"
    chk mdj900.sim "the MDJ-900's buttons in the player" \
      "rm -rf '$W/stick900' &&
       cp -a '$RL/stick' '$W/stick900' &&
       python3 -I tests/mdj900_check.py --prepare '$W/stick900' '$RL/stick' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/sim900.raw' tests/testdata/sim_900.txt --shots '$W' --save-cues --unit 0x05 --stick '$W/stick900' > '$W/sim900.out' 2>&1 &&
       python3 -I tests/mdj900_check.py '$W/sim900.out' '$W/stick900/MDJ/mdj_settings.txt'"
    chk mdj900.first_unit "the same with the first unit's MDJ_KEYMAP.txt" \
      "rm -rf '$W/stick900k' &&
       cp -a '$RL/stick' '$W/stick900k' &&
       python3 -I tests/mdj900_check.py --prepare '$W/stick900k' '$RL/stick' &&
       printf 'PLAY=B2:2\r\nCUE=B0:8\r\nBROWSE_PUSH=B1:531\r\nBACK=B1:1308\r\nDIR_REVERSE=B0:815\r\n' > '$W/stick900k/MDJ_KEYMAP.txt' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/sim900k.raw' tests/testdata/sim_900.txt --shots '$W' --save-cues --unit 0x0d --stick '$W/stick900k' > '$W/sim900k.out' 2>&1 &&
       grep -qx 'keymap overrides: 5' '$W/sim900k.out' &&
       ! grep -q '^keymap:' '$W/sim900k.out' &&
       python3 -I tests/mdj900_check.py '$W/sim900k.out' '$W/stick900k/MDJ/mdj_settings.txt'"
    chk mdj900.directions "BROWSE_DIR= and JOG_DIR= in MDJ_KEYMAP.txt" \
      "rm -rf '$W/stickD0' '$W/stickD1' &&
       mkdir -p '$W/dirs0' '$W/dirs1' '$W/dirs2' &&
       cp -a '$RL/stick' '$W/stickD0' &&
       cp -a '$RL/stick' '$W/stickD1' &&
       printf 'BROWSE_DIR=1\r\nJOG_DIR=-1\r\n' > '$W/stickD1/MDJ_KEYMAP.txt' &&
       '$W/mdj_player' --sim '$W/dirs0/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirs0' --unit 0x0d --stick '$W/stickD0' > '$W/dirs0/log' 2>&1 &&
       '$W/mdj_player' --sim '$W/dirs1/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirs1' --unit 0x0d --stick '$W/stickD1' > '$W/dirs1/log' 2>&1 &&
       '$W/mdj_player' --sim '$W/dirs2/a.raw' tests/testdata/sim_dirs_rev.txt --shots '$W/dirs2' --unit 0x0d --stick '$W/stickD0' > '$W/dirs2/log' 2>&1 &&
       grep -qx 'keymap overrides: 2' '$W/dirs1/log' &&
       cmp '$W/dirs1/a.raw' '$W/dirs2/a.raw' &&
       cmp '$W/dirs1/dirs.ppm' '$W/dirs2/dirs.ppm' &&
       ! cmp -s '$W/dirs0/a.raw' '$W/dirs1/a.raw' &&
       ! cmp -s '$W/dirs0/dirs.ppm' '$W/dirs1/dirs.ppm'"
    chk rotary.sim "the BROWSE knob's false counts through the real input path" \
      "rm -rf '$W/stickR0' '$W/stickR1' &&
       mkdir -p '$W/rot0' '$W/rot1' &&
       cp -a '$RL/stick' '$W/stickR0' &&
       cp -a '$RL/stick' '$W/stickR1' &&
       '$W/mdj_player' --sim '$W/rot0/a.raw' tests/testdata/sim_rotary.txt --shots '$W/rot0' --unit 0x0d --stick '$W/stickR0' > '$W/rot0/log' 2>&1 &&
       '$W/mdj_player' --sim '$W/rot1/a.raw' tests/testdata/sim_rotary_clean.txt --shots '$W/rot1' --unit 0x0d --stick '$W/stickR1' > '$W/rot1/log' 2>&1 &&
       cmp '$W/rot0/rot_b.ppm' '$W/rot1/rot_b.ppm' &&
       cmp '$W/rot0/rot_a.ppm' '$W/rot1/rot_a.ppm' &&
       ! cmp -s '$W/rot1/rot_a.ppm' '$W/rot1/rot_b.ppm'"
    chk mdj900.asan "the MDJ-900's buttons and the directions under ASan+UBSan" \
      "rm -rf '$W/stick900S' &&
       cp -a '$RL/stick' '$W/stick900S' &&
       python3 -I tests/mdj900_check.py --prepare '$W/stick900S' '$RL/stick' &&
       MDJ_SIM_TRACE=1 '$W/player_san' --sim '$W/sim900S.raw' tests/testdata/sim_900.txt --shots '$W' --save-cues --unit 0x05 --stick '$W/stick900S' > '$W/sim900S.out' 2>&1 &&
       python3 -I tests/mdj900_check.py '$W/sim900S.out' '$W/stick900S/MDJ/mdj_settings.txt' &&
       cmp '$W/sim900S.raw' '$W/sim900.raw' &&
       rm -rf '$W/stickDS' &&
       mkdir -p '$W/dirsS1' '$W/dirsS2' &&
       cp -a '$RL/stick' '$W/stickDS' &&
       printf 'BROWSE_DIR=1\r\nJOG_DIR=-1\r\n' > '$W/stickDS/MDJ_KEYMAP.txt' &&
       '$W/player_san' --sim '$W/dirsS1/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirsS1' --unit 0x0d --stick '$W/stickDS' > '$W/dirsS1/log' 2>&1 &&
       '$W/player_san' --sim '$W/dirsS2/a.raw' tests/testdata/sim_dirs_rev.txt --shots '$W/dirsS2' --unit 0x0d --stick '$W/stickD0' > '$W/dirsS2/log' 2>&1 &&
       cmp '$W/dirsS1/a.raw' '$W/dirs1/a.raw' &&
       cmp '$W/dirsS2/a.raw' '$W/dirs2/a.raw' &&
       cmp '$W/dirsS1/dirs.ppm' '$W/dirs1/dirs.ppm' &&
       cmp '$W/dirsS2/dirs.ppm' '$W/dirs2/dirs.ppm'"
    chk transport.sim_asan "test player 4's sessions under ASan+UBSan" \
      "MDJ_SIM_TRACE=1 '$W/player_san' --shots '$W' --sim '$W/transportS.raw' tests/testdata/sim_transport.txt --unit 0x0d $T3 > '$W/transportS.out' 2>&1 &&
       python3 -I tests/transport_check.py '$W/transportS.out' '$W/transportS.raw' '$W/ref.raw' > '$W/transportS_check.out' &&
       grep -q '^PASSED' '$W/transportS_check.out' &&
       cmp '$W/transportS.raw' '$W/transport.raw' &&
       rm -rf '$W/stickRS' &&
       mkdir -p '$W/rotS' &&
       cp -a '$RL/stick' '$W/stickRS' &&
       '$W/player_san' --sim '$W/rotS/a.raw' tests/testdata/sim_rotary.txt --shots '$W/rotS' --unit 0x0d --stick '$W/stickRS' > '$W/rotS/log' 2>&1 &&
       cmp '$W/rotS/rot_b.ppm' '$W/rot1/rot_b.ppm' &&
       cmp '$W/rotS/rot_a.ppm' '$W/rot1/rot_a.ppm'"
    chk transport.sim_slip_asan "the slip rules of test player 5 under ASan+UBSan" \
      "[ \$(grep -c '^  ok   CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a plain pause\\|^  ok   VINYL mode again, PLAY/PAUSE: the SLIP PAUSE as before\\|^  ok   CDJ mode, a plain pause, a 1-beat loop set on it\\|^  ok   SYNC to player 2 on a plain pause in CDJ mode, a 1-beat loop set on it, PLAY: in phase' '$W/transportS_check.out') = 4 ]"
    chk frames.sim "the screen is copied to the panel only where it changed" \
      "rm -rf '$W/stickFR' &&
       cp -a '$RL/stick' '$W/stickFR' &&
       MDJ_SIM_FPS=25 '$W/mdj_player' --sim '$W/simFR.raw' tests/testdata/sim_frames.txt --shots '$W' --unit 0x0d --stick '$W/stickFR' > '$W/frames.out' 2>&1 &&
       python3 -I tests/frames_check.py '$W/frames.out' > '$W/frames_check.out' &&
       grep -q '^PASSED' '$W/frames_check.out'"
    sed -n 's/^        /        frames: /p' "$W/frames_check.out" 2>/dev/null
    chk leds.sim "the MDJ-900's LEDs from the player's state" \
      "rm -rf '$W/stickLE' '$W/servedLE' &&
       cp -a '$RL/stick' '$W/stickLE' &&
       cp -a '$RL/stick' '$W/servedLE' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simLE.raw' tests/testdata/sim_leds.txt --shots '$W' --unit 0x0d --stick '$W/stickLE' --link-serve '$W/servedLE' 27221 --link-peer 27221 > '$W/leds.out' 2>&1 &&
       python3 -I tests/leds_check.py '$W/leds.out' | kept | grep -q '^PASSED'"
    chk frames.asan "the screen's copy and the LEDs under ASan+UBSan" \
      "rm -rf '$W/stickFRS' &&
       cp -a '$RL/stick' '$W/stickFRS' &&
       MDJ_SIM_FPS=25 '$W/player_san' --sim '$W/simFRS.raw' tests/testdata/sim_frames.txt --shots '$W' --unit 0x0d --stick '$W/stickFRS' > '$W/framesS.out' 2>&1 &&
       python3 -I tests/frames_check.py '$W/framesS.out' | kept | grep -q '^PASSED' &&
       rm -rf '$W/stickLES' '$W/servedLES' &&
       cp -a '$RL/stick' '$W/stickLES' &&
       cp -a '$RL/stick' '$W/servedLES' &&
       MDJ_SIM_TRACE=1 '$W/player_san' --sim '$W/simLES.raw' tests/testdata/sim_leds.txt --shots '$W' --unit 0x0d --stick '$W/stickLES' --link-serve '$W/servedLES' 27222 --link-peer 27222 > '$W/ledsS.out' 2>&1 &&
       python3 -I tests/leds_check.py '$W/ledsS.out' | kept | grep -q '^PASSED' &&
       [ \"\$(grep '^sim: leds ' '$W/ledsS.out')\" = \"\$(grep '^sim: leds ' '$W/leds.out')\" ]"
    chk link.sim "a LINK session: the other player's stick browsed and played" \
      "rm -rf '$W/served' '$W/stickL' '$W/emptyS' '$W/lk' &&
       cp -a '$RL/stick' '$W/served' &&
       cp -a '$RL/stick' '$W/stickL' &&
       mkdir -p '$W/emptyS' '$W/lk' &&
       '$W/mdj_player' --sim '$W/simLinkR.raw' tests/testdata/sim_link.txt --shots '$W/lk' --stick '$W/emptyS' --link-serve '$W/served' 27211 --link-peer 27211 > '$W/linkR.out' 2>&1 &&
       grep -q \"link: library of .*\$LIB_TRACKS tracks\" '$W/linkR.out' &&
       grep -q 'sim: LOAD 522 .* from the LINK player: ok' '$W/linkR.out' &&
       [ \$(grep -c \"bytes in .* \$LIB_TRACKS tracks\" '$W/linkR.out') = 1 ] &&
       grep -q \"unchanged since our copy (\$LIB_TRACKS tracks): not fetched again\" '$W/linkR.out' &&
       [ \$(grep -c 'sim: LINK -> browsing' '$W/linkR.out') = 2 ] &&
       grep -vE '^[0-9]+ +(UN)?LINK *\$' tests/testdata/sim_link.txt > '$W/sim_link_local.txt' &&
       '$W/mdj_player' --sim '$W/simLinkL.raw' '$W/sim_link_local.txt' --shots '$W' --stick '$W/stickL' > '$W/linkL.out' 2>&1 &&
       grep -q 'sim: LOAD 522 .*: ok' '$W/linkL.out' &&
       cmp '$W/simLinkR.raw' '$W/simLinkL.raw'"
    chk link.sim_asan "the LINK and BEAT SYNC sessions under ASan+UBSan" \
      "'$W/player_san' --sim '$W/simLinkS.raw' tests/testdata/sim_link.txt --shots '$W/lk' --stick '$W/emptyS' --link-serve '$W/served' 27212 --link-peer 27212 > '$W/linkS.out' 2>&1 &&
       cmp '$W/simLinkS.raw' '$W/simLinkL.raw' &&
       rm -rf '$W/stickS2' &&
       cp -a '$RL/stick' '$W/stickS2' &&
       MDJ_SIM_TRACE=1 '$W/player_san' --sim '$W/simSyncS.raw' tests/testdata/sim_sync.txt --shots '$W' --stick '$W/stickS2' > '$W/syncS.out' 2>&1 &&
       python3 -I tests/sync_check.py '$W/syncS.out' &&
       cmp '$W/simSyncS.raw' '$W/simSync.raw'"
    if [ -d "$RL/prolink" ]; then
      chk prolink.captures "the real Pro DJ Link captures decode and rebuild" \
        "python3 -I tests/pcap_extract.py \$(ls '$RL'/prolink/*.pcap '$RL'/prolink/*.pcapng | sort) > '$W/pl_packets.txt' &&
         [ \$(wc -l < '$W/pl_packets.txt') = 23948 ] &&
         '$W/prolink_test' '$W/pl_packets.txt' | kept | grep -q '^PASSED' &&
         '$W/sync_test' '$W/pl_packets.txt' > '$W/syncrep.txt' &&
         grep -q '^PASSED' '$W/syncrep.txt' &&
         grep -q '^  ok   in every status the real player 2 sent, our MASTER and Mh were the same (224 statuses)' '$W/syncrep.txt' &&
         grep -q '^  ok   and our Sync_n: one more than any other player.s each time master left us (224 of 224)' '$W/syncrep.txt'"
    else pskip "prolink.captures: the real Pro DJ Link captures (Addendum 55): MDJ_REAL/prolink (tests/real_dir.py --prolink DYSENTERY_CHECKOUT)"; fi
    if [ "$(id -u)" = 0 ] && command -v unshare >/dev/null 2>&1 && command -v nsenter >/dev/null 2>&1; then
      chk prolink_net.host "Pro DJ Link on a real network, against a CDJ stand-in" \
        "python3 -I tests/prolink_interop.py '$W/mdj_player' '$RL/stick' '$W/pni' > '$W/pni.txt' 2>&1;
         grep -q '^prolink interop: ' '$W/pni.txt'"
      sed -n 's/^prolink interop: \(.*\)/        \1/p' "$W/pni.txt" 2>/dev/null | cut -c1-400
      # needs: prolink_net.host
      chk prolink_net.waits "the beat thread's waits in that session" \
        "grep -Eq '^sim: beat thread: .*its waits ended: [1-9][0-9]* by a post, [1-9][0-9]* at their time, 0 early, 0 failed\$' '$W/pni/net.out'"
      chk prolink_net.tsan "the same network session under ThreadSanitizer" \
        "{
           [ -x '$W/player_tsan' ] ||
           gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/player_tsan' src/mdj_player.c $MAD -lpthread -lm;
         } &&
         python3 -I tests/prolink_interop.py --tsan '$W/player_tsan' '$RL/stick' '$W/pniT' > '$W/pniT.txt' 2>&1;
         grep -q '^prolink interop (ThreadSanitizer build: no race): ' '$W/pniT.txt'"
      chk twoaddr.host "Pro DJ Link with more than one address on the interface" \
        "python3 -I tests/prolink_twoaddr.py '$W/mdj_player' '$RL/stick' '$W/pn2' > '$W/pn2.txt' 2>&1;
         grep -q '^prolink two addresses: ' '$W/pn2.txt'"
      chk twoaddr.tsan "the same under ThreadSanitizer" \
        "{
           [ -x '$W/player_tsan' ] ||
           gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/player_tsan' src/mdj_player.c $MAD -lpthread -lm;
         } &&
         python3 -I tests/prolink_twoaddr.py --tsan '$W/player_tsan' '$RL/stick' '$W/pn2T' > '$W/pn2T.txt' 2>&1;
         grep -q '^prolink two addresses: ' '$W/pn2T.txt'"
    else pskip "prolink_net.host to twoaddr.tsan (5 checks): the Pro DJ Link network legs (Addendum 55): two network namespaces need root, unshare and nsenter"; fi
    chk autocue.levels "AUTO CUE at a dB level" \
      "printf 'auto_cue=1\nauto_cue_level=0\nrb_settings=0\n' > '$W/ac.txt' &&
       T36=\$('$W/mdj_player' --shots '$W' --sim '$W/simAC.raw' tests/testdata/sim_library.txt --stick '$W/stick' --settings '$W/ac.txt' 2>&1 | kept | grep -m1 'auto cue' | sed 's/.*at \([0-9.]*\) s.*/\1/') &&
       printf 'auto_cue=1\nauto_cue_level=7\nrb_settings=0\n' > '$W/ac7.txt' &&
       T78=\$('$W/mdj_player' --shots '$W' --sim '$W/simAC7.raw' tests/testdata/sim_library.txt --stick '$W/stick' --settings '$W/ac7.txt' 2>&1 | kept | grep -m1 'auto cue' | sed 's/.*at \([0-9.]*\) s.*/\1/') &&
       awk -v a=\"\$T36\" -v b=\"\$T78\" 'BEGIN{exit !(a>0 && b>0 && a>=b)}' &&
       printf 'auto_cue=0\nrb_settings=0\n' > '$W/ac0.txt' &&
       ! '$W/mdj_player' --shots '$W' --sim '$W/simAC0.raw' tests/testdata/sim_library.txt --stick '$W/stick' --settings '$W/ac0.txt' 2>&1 | kept | grep -q 'auto cue\|my settings'"
    chk usb.sim "the stick pulled and put back" \
      "cp '$RA.DAT' '$W/usb.DAT' &&
       cp '$RA.EXT' '$W/usb.EXT' &&
       '$W/mp3dump' '$RA.mp3' '$W/ta.ref.raw' &&
       MDJ_SIM_REF='$W/ta.ref.raw' MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simUSB.raw' tests/testdata/sim_usb.txt --track '$RA.mp3' '$W/usb.DAT' '$W/usb.EXT' --shots '$W' > '$W/simUSB.txt' 2>&1 &&
       grep -q 'self-check ok' '$W/simUSB.txt' &&
       [ \$(grep -c 'usb: track reopened' '$W/simUSB.txt') = 2 ] &&
       [ \$(grep -c 'USB REMOVED: PAUSED' '$W/simUSB.txt') = 1 ] &&
       P=\$(grep -m1 'underrun #' '$W/simUSB.txt' | sed 's/.* pos \([0-9]*\) window.*/\1/') &&
       grep -q \"ev 61000 PLAY 0 0 -> pos \$P playing 1\" '$W/simUSB.txt' &&
       grep -q 'ev 12000 USB 0 0 -> pos [0-9]* playing 1' '$W/simUSB.txt' &&
       grep -q 'ev 60000 USB 1 0 -> pos [0-9]* playing 0' '$W/simUSB.txt' &&
       rm -rf '$W/stick/MDJ' &&
       '$W/mdj_player' --sim '$W/simUSBL.raw' tests/testdata/sim_usb.txt --stick '$W/stick' --shots '$W' > '$W/simUSBL.txt' 2>&1 &&
       grep -q 'sim: LOAD 522 .*: ok' '$W/simUSBL.txt' &&
       [ \$(grep -c 'library reloaded' '$W/simUSBL.txt') = 2 ]"
    chk cuewrite.setting_off "cue_write=0 holds from the first mount" \
      "rm -rf '$W/stickCW' &&
       cp -a '$RL/stick' '$W/stickCW' &&
       rm -rf '$W/stickCW/MDJ' &&
       mkdir -p '$W/stickCW/MDJ' &&
       printf 'cue_write=0\n' > '$W/stickCW/MDJ/mdj_settings.txt' &&
       '$W/mdj_player' --sim '$W/simCW.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickCW' > '$W/simCW.txt' 2>&1 &&
       grep -q 'cue write-back off\$' '$W/simCW.txt' &&
       ! grep -q 'cue write-back on' '$W/simCW.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simCW.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickCW/PIONEER' &&
       grep -q '^sim: LOAD 134 -> .*: ok\$' '$W/simCW.txt' &&
       grep -q 'toast: CUES NOT SAVED: WRITE-BACK OFF' '$W/simCW.txt'"
    chk cuewrite.pulled "a cue edit pending while the stick is pulled and put back" \
      "rm -rf '$W/stickCU' &&
       cp -a '$RL/stick' '$W/stickCU' &&
       rm -rf '$W/stickCU/MDJ' &&
       mkdir -p '$W/stickCU/MDJ' &&
       printf stale > '$W/stickCU/MDJ/mdj_cues_dat.tmp' &&
       printf stale > '$W/stickCU/MDJ/mdj_cues_ext.tmp' &&
       '$W/mdj_player' --sim '$W/simCU.raw' tests/testdata/sim_cuewrite_usb.txt --shots '$W' --save-cues --stick '$W/stickCU' > '$W/simCU.txt' 2>&1 &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simCU.txt' &&
       { diff -rq '$RL/stick/PIONEER' '$W/stickCU/PIONEER' > '$W/simCU.diff' || true; } &&
       [ \$(wc -l < '$W/simCU.diff') = 2 ] &&
       grep -q 'ANLZ0000.DAT differ' '$W/simCU.diff' &&
       grep -q 'ANLZ0000.EXT differ' '$W/simCU.diff' &&
       [ -z \"\$(find '$W/stickCU' -name '*.tmp')\" ] &&
       [ \"\$(grep -E '^(sim: USB 1 |cues: wrote |sim: [0-9]+ frames)' '$W/simCU.txt' | sed -E 's/^sim: USB.*/U/;s/^cues.*/W/;s/^sim.*/R/' | tr -d '\n')\" = UWR ] &&
       grep -q \"^sim: USB 1 -> mounted (library \$LIB_TRACKS tracks\" '$W/simCU.txt'"
    chk cuewrite.readonly "MDJ_READONLY turns cue write-back off" \
      "rm -rf '$W/stickRO1' &&
       cp -a '$RL/stick' '$W/stickRO1' &&
       rm -rf '$W/stickRO1/MDJ' &&
       : > '$W/stickRO1/MDJ_READONLY' &&
       '$W/mdj_player' --sim '$W/simRO1.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickRO1' > '$W/simRO1.txt' 2>&1 &&
       grep -q '^sim: LOAD 134 -> .*: ok\$' '$W/simRO1.txt' &&
       grep -q 'cue write-back off\$' '$W/simRO1.txt' &&
       ! grep -q 'cue write-back on' '$W/simRO1.txt' &&
       grep -q 'toast: CUES NOT SAVED: WRITE-BACK OFF' '$W/simRO1.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simRO1.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickRO1/PIONEER' &&
       [ ! -e '$W/stickRO1/MDJ' ]"
    chk cuewrite.readonly_forms "MDJ_READONLY and cue_write as people write them" \
      "rm -rf '$W/stickRO2' &&
       cp -a '$RL/stick' '$W/stickRO2' &&
       rm -rf '$W/stickRO2/MDJ' &&
       : > '$W/stickRO2/mdj_readonly.TXT' &&
       '$W/mdj_player' --sim '$W/simRO2.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickRO2' > '$W/simRO2.txt' 2>&1 &&
       grep -q 'cue write-back off\$' '$W/simRO2.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simRO2.txt' &&
       rm -f '$W/stickRO2/mdj_readonly.TXT' &&
       mkdir -p '$W/stickRO2/MDJ' &&
       printf '\357\273\277Cue_Write = 0\r\n' > '$W/stickRO2/MDJ/mdj_settings.txt' &&
       '$W/mdj_player' --sim '$W/simRO3.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickRO2' > '$W/simRO3.txt' 2>&1 &&
       grep -q '^settings: .*(1 keys)' '$W/simRO3.txt' &&
       grep -q 'cue write-back off\$' '$W/simRO3.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simRO3.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickRO2/PIONEER'"
    chk cuewrite.fails_safe "a cue_write line it cannot read turns write-back off" \
      "rm -rf '$W/stickS5' &&
       cp -a '$RL/stick' '$W/stickS5' &&
       rm -rf '$W/stickS5/MDJ' &&
       mkdir -p '$W/stickS5/MDJ' &&
       printf 'cue_write=off\n' > '$W/stickS5/MDJ/mdj_settings.txt' &&
       '$W/mdj_player' --sim '$W/simS5a.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickS5' > '$W/simS5a.txt' 2>&1 &&
       grep -q 'cue_write is not 0 or 1: cue write-back off\$' '$W/simS5a.txt' &&
       grep -q '^library: .*; cue write-back off\$' '$W/simS5a.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS5a.txt' &&
       printf '\377\376c\000u\000e\000_\000w\000r\000i\000t\000e\000=\0001\000\r\000\n\000' > '$W/stickS5/MDJ/mdj_settings.txt' &&
       cp '$W/stickS5/MDJ/mdj_settings.txt' '$W/settingsS5.u16' &&
       '$W/mdj_player' --sim '$W/simS5b.raw' tests/testdata/sim_replace.txt --shots '$W' --save-cues --stick '$W/stickS5' > '$W/simS5b.txt' 2>&1 &&
       grep -q 'mdj_settings.txt is not plain text (UTF-16, RTF or a NUL byte)' '$W/simS5b.txt' &&
       grep -q '^library: .*; cue write-back off\$' '$W/simS5b.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS5b.txt' &&
       grep -q 'mdj_settings.txt not overwritten: it is not text the player reads\$' '$W/simS5b.txt' &&
       cmp '$W/settingsS5.u16' '$W/stickS5/MDJ/mdj_settings.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickS5/PIONEER'"
    chk cuewrite.unreadable "a pair file that cannot be read at load means no write-back" \
      "rm -rf '$W/stickS7' &&
       cp -a '$RL/stick' '$W/stickS7' &&
       rm -rf '$W/stickS7/MDJ' &&
       rm -f '$W/stickS7/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' &&
       mkdir '$W/stickS7/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' &&
       '$W/mdj_player' --sim '$W/simS7.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickS7' > '$W/simS7.txt' 2>&1 &&
       grep -q 'ANLZ0000.DAT is there but cannot be read' '$W/simS7.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS7.txt' &&
       cmp '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' '$W/stickS7/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT'"
    chk cuewrite.not_ours "a pair whose files would not come back byte for byte is left alone" \
      "rm -rf '$W/stickS6' &&
       cp -a '$RL/stick' '$W/stickS6' &&
       rm -rf '$W/stickS6/MDJ' &&
       A='$W/stickS6/PIONEER/USBANLZ/P000/00000D32' &&
       python3 -I tests/anlz_odd.py \$A/ANLZ0000.DAT \$A/ANLZ0000.EXT '$W/oddS6.DAT' > /dev/null &&
       cp '$W/oddS6.DAT' \$A/ANLZ0000.DAT &&
       '$W/mdj_player' --sim '$W/simS6.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickS6' > '$W/simS6.txt' 2>&1 &&
       grep -q 'ANLZ0000.DAT: a write-back would change bytes the player does not model' '$W/simS6.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS6.txt' &&
       cmp '$W/oddS6.DAT' \$A/ANLZ0000.DAT &&
       cmp '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' \$A/ANLZ0000.EXT"
    chk cuewrite.would_grow "a pair whose write-back would grow the DAT is refused" \
      "rm -rf '$W/stickS4' &&
       cp -a '$RL/stick' '$W/stickS4' &&
       rm -rf '$W/stickS4/MDJ' &&
       A='$W/stickS4/PIONEER/USBANLZ/P000/00000D32' &&
       python3 -I tests/anlz_odd.py --s6grow \$A/ANLZ0000.DAT \$A/ANLZ0000.EXT '$W/s4.DAT' '$W/s4.EXT' > /dev/null &&
       cp '$W/s4.DAT' \$A/ANLZ0000.DAT &&
       cp '$W/s4.EXT' \$A/ANLZ0000.EXT &&
       '$W/mdj_player' --sim '$W/simS4.raw' tests/testdata/sim_cuewrite.txt --shots '$W' --save-cues --stick '$W/stickS4' > '$W/simS4.txt' 2>&1 &&
       grep -q 'ANLZ0000.DAT: a write-back would change bytes the player does not model' '$W/simS4.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simS4.txt' &&
       cmp '$W/s4.DAT' \$A/ANLZ0000.DAT &&
       cmp '$W/s4.EXT' \$A/ANLZ0000.EXT"
    chk cuewrite.no_folder "an MDJ/ that cannot be made durable stops the write" \
      "rm -rf '$W/stickS6f' &&
       cp -a '$RL/stick' '$W/stickS6f' &&
       rm -rf '$W/stickS6f/MDJ' &&
       MDJ_SIM_FSYNC_FAIL=1 '$W/mdj_player' --sim '$W/simS6f.raw' tests/testdata/sim_replace.txt --shots '$W' --save-cues --stick '$W/stickS6f' > '$W/simS6f.txt' 2>&1 &&
       grep -q 'sim: 0 cue write(s), [1-9] error(s)' '$W/simS6f.txt' &&
       grep -q 'cues: write failed' '$W/simS6f.txt' &&
       grep -q 'settings: MDJ/ could not be made durable on the stick' '$W/simS6f.txt' &&
       [ ! -e '$W/stickS6f/MDJ/mdj_settings.txt' ] &&
       diff -rq '$RL/stick/PIONEER' '$W/stickS6f/PIONEER'"
    chk diag.no_folder "a diagnostics folder that cannot be made durable gets no file" \
      "rm -rf '$W/stickDF' &&
       cp -a '$RL/stick' '$W/stickDF' &&
       rm -rf '$W/stickDF/MDJ' &&
       : > '$W/stickDF/MDJ_DIAG' &&
       MDJ_SIM_FSYNC_FAIL=1 '$W/mdj_player' --sim '$W/simDF.raw' tests/testdata/sim_diag.txt --shots '$W' --stick '$W/stickDF' > '$W/simDF.txt' 2>&1 &&
       grep -q 'diag: .*/MDJ/diag/0 could not be made durable' '$W/simDF.txt' &&
       [ -e '$W/stickDF/MDJ_DIAG' ] &&
       [ -d '$W/stickDF/MDJ/diag/0' ] &&
       ! ls -A '$W/stickDF/MDJ/diag/0' | grep -q . &&
       diff -rq '$RL/stick/PIONEER' '$W/stickDF/PIONEER'"
    chk stickwrite.host "the stick write paths as the device drives them, host, ASan+UBSan and 32-bit" \
      "rm -rf '$W/swt' &&
       mkdir -p '$W/swt/stick/PIONEER/rekordbox' &&
       ln -s '$RL/stick/PIONEER/rekordbox/export.pdb' '$W/swt/stick/PIONEER/rekordbox/export.pdb' &&
       for f in $MAD; do
         gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/swt/'\$(basename \$f .c).o ||
         exit 1;
       done &&
       gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/swt/host' tests/stickwrite_test.c $MAD -lpthread -lm &&
       gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/swt/san' tests/stickwrite_test.c \$(for o in $MADO; do printf '%s ' '$W/swt/'\$o.o; done) -lpthread -lm &&
       $X32 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/swt/x32' tests/stickwrite_test.c $MAD &&
       for b in host san x32; do
         rm -rf '$W/swt/stick/MDJ' '$W/swt/w' &&
         mkdir '$W/swt/w' &&
         '$W/swt/'\$b '$W/swt/stick' '$W/swt/w' '$W/swt/'\$b.log > '$W/swt/'\$b.out 2>&1 &&
         grep -q '^PASSED$' '$W/swt/'\$b.out ||
         exit 1;
       done"
    chk cuewrite.one_toast "with write-back off the toast says so once a track" \
      "rm -rf '$W/stickS27' &&
       cp -a '$RL/stick' '$W/stickS27' &&
       rm -rf '$W/stickS27/MDJ' &&
       : > '$W/stickS27/MDJ_READONLY' &&
       '$W/mdj_player' --sim '$W/simS27.raw' tests/testdata/sim_cuewrite_twice.txt --shots '$W' --save-cues --stick '$W/stickS27' > '$W/simS27.txt' 2>&1 &&
       [ \$(grep -c 'cues: not written: cue write-back is off' '$W/simS27.txt') = 2 ] &&
       [ \$(grep -c '^toast: CUES NOT SAVED: WRITE-BACK OFF\$' '$W/simS27.txt') = 1 ] &&
       diff -rq '$RL/stick/PIONEER' '$W/stickS27/PIONEER'"
    chk cuewrite.out_long "an edit pending while the stick stays out is written once it is back" \
      "rm -rf '$W/stickCO' &&
       cp -a '$RL/stick' '$W/stickCO' &&
       rm -rf '$W/stickCO/MDJ' &&
       '$W/mdj_player' --sim '$W/simCO.raw' tests/testdata/sim_cuewrite_out.txt --shots '$W' --save-cues --stick '$W/stickCO' > '$W/simCO.txt' 2>&1 &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simCO.txt' &&
       [ \"\$(grep -E '^(sim: USB 1 |cues: wrote |sim: [0-9]+ frames)' '$W/simCO.txt' | sed -E 's/^sim: USB.*/U/;s/^cues.*/W/;s/^sim.*/R/' | tr -d '\n')\" = UWR ] &&
       { diff -rq '$RL/stick/PIONEER' '$W/stickCO/PIONEER' > '$W/simCO.diff' || true; } &&
       [ \$(wc -l < '$W/simCO.diff') = 2 ] &&
       grep -q 'ANLZ0000.DAT differ' '$W/simCO.diff' &&
       grep -q 'ANLZ0000.EXT differ' '$W/simCO.diff' &&
       printf '0 LOAD 134\n500 SEEK 30000\n600 CUE_DOWN\n700 CUE_UP\n800 MEM\n1200 USB 0\n3000 END\n' > '$W/cuout2.txt' &&
       rm -rf '$W/stickCO' &&
       cp -a '$RL/stick' '$W/stickCO' &&
       rm -rf '$W/stickCO/MDJ' &&
       '$W/mdj_player' --sim '$W/simCO2.raw' '$W/cuout2.txt' --shots '$W' --save-cues --stick '$W/stickCO' > '$W/simCO2.txt' 2>&1 &&
       grep -q '^cues: not written: the stick is out, and the track is unloaded' '$W/simCO2.txt' &&
       grep -q 'toast: CUES NOT SAVED: USB REMOVED' '$W/simCO2.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/simCO2.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickCO/PIONEER'"
    chk cuewrite.swapped "a stick swapped while an edit is pending is not written" \
      "rm -rf '$W/stickSW' &&
       cp -a '$RL/stick' '$W/stickSW' &&
       rm -rf '$W/stickSW/MDJ' &&
       bash tests/stick_swap.sh '$W/mdj_player' '$W/stickSW' same '$W/swS' &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/swS/log.txt' &&
       [ \"\$(grep -E '^(cues: wrote |sim: [0-9]+ frames)' '$W/swS/log.txt' | sed -E 's/^cues.*/W/;s/^sim.*/R/' | tr -d '\n')\" = WR ] &&
       [ \$(diff '$W/swS/before.sum' '$W/swS/after.sum' | grep -c '^>') = 2 ] &&
       rm -rf '$W/stickSW' &&
       cp -a '$RL/stick' '$W/stickSW' &&
       rm -rf '$W/stickSW/MDJ' &&
       bash tests/stick_swap.sh '$W/mdj_player' '$W/stickSW' other '$W/swO' &&
       grep -q '^cues: the stick.s DAT is not the file this track was loaded from' '$W/swO/log.txt' &&
       grep -q 'toast: OTHER USB: CUES NOT SAVED' '$W/swO/log.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/swO/log.txt' &&
       cmp -s '$W/swO/before.sum' '$W/swO/after.sum' &&
       [ ! -e '$W/stickSW/MDJ' ]"
    chk cuewrite.absent "a stick without the loaded track's files is not written" \
      "rm -rf '$W/stickAB' &&
       cp -a '$RL/stick' '$W/stickAB' &&
       rm -rf '$W/stickAB/MDJ' &&
       bash tests/stick_swap.sh '$W/mdj_player' '$W/stickAB' absent '$W/swA' &&
       grep -q 'toast: OTHER USB: CUES NOT SAVED' '$W/swA/log.txt' &&
       ! grep -q 'retry\|USB WRITE ERROR' '$W/swA/log.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/swA/log.txt' &&
       [ ! -e '$W/stickAB/MDJ' ] &&
       cmp -s '$W/swA/before.sum' '$W/swA/after.sum'"
    chk cuewrite.appeared "files absent at the load and there after a pull are not written" \
      "rm -rf '$W/stickAP' &&
       cp -a '$RL/stick' '$W/stickAP' &&
       rm -rf '$W/stickAP/MDJ' &&
       bash tests/stick_swap.sh '$W/mdj_player' '$W/stickAP' appear '$W/swP' &&
       grep -q 'toast: CUES NOT SAVED: NO ANLZ FILE' '$W/swP/log.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/swP/log.txt' &&
       cmp -s '$W/swP/before.sum' '$W/swP/after.sum'"
    chk cuewrite.one_unreadable "one of the pair unreadable when the write is due: neither is written" \
      "rm -rf '$W/stickUR' &&
       cp -a '$RL/stick' '$W/stickUR' &&
       rm -rf '$W/stickUR/MDJ' &&
       bash tests/stick_swap.sh '$W/mdj_player' '$W/stickUR' unreadable '$W/swU' &&
       [ \$(grep -c '^cues: write failed (DAT -1, EXT 0; neither file written)' '$W/swU/log.txt') = 2 ] &&
       grep -q 'sim: 0 cue write(s), 2 error(s)' '$W/swU/log.txt' &&
       cmp -s '$W/swU/before.sum' '$W/swU/after.sum'"
    chk cuewrite.asan "the cue write-back under ASan+UBSan with leak checks" \
      "rm -rf '$W/stickT3' &&
       cp -a '$RL/stick' '$W/stickT3' &&
       rm -rf '$W/stickT3/MDJ' &&
       bash tests/stick_swap.sh '$W/player_san' '$W/stickT3' same '$W/t3S' &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/t3S/log.txt' &&
       rm -rf '$W/stickT3' &&
       cp -a '$RL/stick' '$W/stickT3' &&
       rm -rf '$W/stickT3/MDJ' &&
       bash tests/stick_swap.sh '$W/player_san' '$W/stickT3' other '$W/t3O' &&
       grep -q 'toast: OTHER USB: CUES NOT SAVED' '$W/t3O/log.txt' &&
       grep -q 'sim: 0 cue write(s), 0 error(s)' '$W/t3O/log.txt' &&
       rm -rf '$W/stickT3' &&
       cp -a '$RL/stick' '$W/stickT3' &&
       rm -rf '$W/stickT3/MDJ' &&
       bash tests/stick_swap.sh '$W/player_san' '$W/stickT3' unreadable '$W/t3U' &&
       grep -q 'sim: 0 cue write(s), 2 error(s)' '$W/t3U/log.txt' &&
       ! grep -q -E 'ERROR: (AddressSanitizer|LeakSanitizer)|runtime error' '$W/t3S/log.txt' '$W/t3O/log.txt' '$W/t3U/log.txt'"
    if [ "$(id -u)" = 0 ]; then
      chk cuewrite.full_stick "a cue edit on a nearly full stick changes neither file" \
        "M='$W/stickFull';
         mkdir -p \"\$M\" &&
         mount -t tmpfs -o size=48m tmpfs \"\$M\" ||
         exit 1;
         (
           cp -a '$RL/stick/.' \"\$M/\" &&
           rm -rf \"\$M/MDJ\" &&
           a=\$(df -B1 --output=avail \"\$M\" | tail -1) &&
           head -c \$((a-65536)) /dev/zero > \"\$M/filler.bin\" &&
           f=\$(df -B1 --output=avail \"\$M\" | tail -1) &&
           [ \$f -gt 12288 ] &&
           [ \$f -lt 197549 ] &&
           '$W/mdj_player' --sim '$W/simFull.raw' tests/testdata/sim_cuewrite_full.txt --shots '$W' --save-cues --stick \"\$M\" > '$W/simFull.txt' 2>&1 &&
           [ \$(grep -c '^cues: write failed .*(DAT 0, EXT -1: No space left on device; neither file written)' '$W/simFull.txt') = 3 ] &&
           grep -q 'toast: USB WRITE ERROR: CUES NOT SAVED' '$W/simFull.txt' &&
           grep -q 'sim: 0 cue write(s), 3 error(s)' '$W/simFull.txt' &&
           cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' \"\$M/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT\" &&
           cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' \"\$M/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT\" &&
           [ -z \"\$(find \"\$M\" -name '*.tmp')\" ]
         );
         r=\$?;
         umount \"\$M\";
         exit \$r"
    else
      chk cuewrite.size_limit "a cue edit whose temp file cannot be written changes neither file" \
        "rm -rf '$W/stickFS' &&
         cp -a '$RL/stick' '$W/stickFS' &&
         rm -rf '$W/stickFS/MDJ' &&
         (
           trap '' XFSZ;
           ulimit -f 64;
           exec '$W/mdj_player' --sim /dev/null tests/testdata/sim_cuewrite_full.txt --shots '$W' --save-cues --stick '$W/stickFS' ) > '$W/simFS.txt' 2>&1 &&
         [ \$(grep -c '^cues: write failed .*(DAT 0, EXT -1: File too large; neither file written)' '$W/simFS.txt') = 3 ] &&
         grep -q 'toast: USB WRITE ERROR: CUES NOT SAVED' '$W/simFS.txt' &&
         grep -q 'sim: 0 cue write(s), 3 error(s)' '$W/simFS.txt' &&
         cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' '$W/stickFS/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' &&
         cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' '$W/stickFS/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' &&
         [ -z \"\$(find '$W/stickFS' -name '*.tmp')\" ]"
    fi
    chk cuewrite.remount_fails "a write whose read-only remount fails is written again" \
      "rm -rf '$W/stickRV' &&
       cp -a '$RL/stick' '$W/stickRV' &&
       rm -rf '$W/stickRV/MDJ' &&
       MDJ_SIM_ROFAIL=1 bash tests/stick_swap.sh '$W/mdj_player' '$W/stickRV' revert '$W/swR' &&
       grep -q '^remount ro .*: Input/output error\$' '$W/swR/log.txt' &&
       grep -q '^cues: write failed (DAT 1, EXT 1: Input/output error; both written, not known to be on the stick) ' '$W/swR/log.txt' &&
       [ \"\$(grep -E '^(cues: write failed|sim: USB 1 -> mounted|cues: wrote 3 entries \(DAT ok, EXT ok\)\$)' '$W/swR/log.txt' | sed -E 's/^cues: write .*/F/;s/^sim.*/U/;s/^cues: wrote.*/W/' | tr -d '\n')\" = FUW ] &&
       ! grep -q 'OTHER USB' '$W/swR/log.txt' &&
       grep -q 'sim: 1 cue write(s), 1 error(s)' '$W/swR/log.txt' &&
       [ \$(diff '$W/swR/before.sum' '$W/swR/after.sum' | grep -c '^>') = 2 ]"
    chk cuewrite.holds_old "an unconfirmed replace keeps the old file open until the stick is synced" \
      "rm -rf '$W/stickPE' &&
       cp -R '$RL/stick' '$W/stickPE' &&
       rm -rf '$W/stickPE/MDJ' &&
       mkdir '$W/stickPE/MDJ' &&
       printf 'zoom=1\n' > '$W/stickPE/MDJ/mdj_settings.txt' &&
       chmod 333 '$W/stickPE/MDJ' &&
       ND='' &&
       {
         [ \"\$(id -u)\" != 0 ] ||
         ND='setpriv --inh-caps=-dac_override,-dac_read_search --bounding-set=-dac_override,-dac_read_search';
       } &&
       \$ND '$W/mdj_player' --sim /dev/null tests/testdata/sim_replace.txt --shots '$W' --save-cues --stick '$W/stickPE' > '$W/simPE.txt' 2>&1;
       r=\$?;
       chmod 755 '$W/stickPE/MDJ';
       [ \$r = 0 ] &&
       [ \$(grep -c '^usb: the stick synced with 2 replaced file(s) held open (the remount: Device or resource busy), then let go\$' '$W/simPE.txt') = 2 ] &&
       grep -q '^usb: the stick synced with 1 replaced file(s) held open (the remount: Device or resource busy), then let go\$' '$W/simPE.txt' &&
       ! grep -q '^remount ro' '$W/simPE.txt' &&
       grep -q '^cues: write failed (DAT 1, EXT 1: Permission denied; both written, not known to be on the stick) ' '$W/simPE.txt' &&
       grep -q '^cues: write failed (DAT 1, EXT 1: Permission denied; both written, not known to be on the stick), and the track is unloaded: not tried again\$' '$W/simPE.txt' &&
       grep -q '^toast: USB WRITE ERROR: CUES NOT SAVED\$' '$W/simPE.txt' &&
       grep -q 'sim: 0 cue write(s), 2 error(s)' '$W/simPE.txt' &&
       ! cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' '$W/stickPE/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.DAT' &&
       ! cmp -s '$RL/stick/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' '$W/stickPE/PIONEER/USBANLZ/P000/00000D32/ANLZ0000.EXT' &&
       [ \"\$(ls '$W/stickPE/MDJ')\" = mdj_settings.txt ] &&
       grep -q '^zoom=2\$' '$W/stickPE/MDJ/mdj_settings.txt'"
    chk cuewrite.lost_said "an edit whose write fails at the unload is said lost" \
      "rm -rf '$W/stickUL' &&
       cp -a '$RL/stick' '$W/stickUL' &&
       rm -rf '$W/stickUL/MDJ' &&
       (
         trap '' XFSZ;
         ulimit -f 64;
         exec '$W/mdj_player' --sim /dev/null tests/testdata/sim_cuewrite_unload.txt --shots '$W' --save-cues --stick '$W/stickUL' ) > '$W/simUL.txt' 2>&1 &&
       grep -q '^cues: write failed (DAT 0, EXT -1: File too large; neither file written) ' '$W/simUL.txt' &&
       grep -q '^cues: write failed (DAT 0, EXT -1: File too large; neither file written), and the track is unloaded: not tried again\$' '$W/simUL.txt' &&
       grep -q '^cues: not written: the write failed, and the track is unloaded\$' '$W/simUL.txt' &&
       grep -q '^toast: USB WRITE ERROR: CUES NOT SAVED\$' '$W/simUL.txt' &&
       grep -q '^sim: LOAD 522 -> .*: ok\$' '$W/simUL.txt' &&
       grep -q 'sim: 0 cue write(s), 2 error(s)' '$W/simUL.txt' &&
       diff -rq '$RL/stick/PIONEER' '$W/stickUL/PIONEER'"
    if command -v ffmpeg >/dev/null 2>&1; then
      chk lossless.copies "lossless copies of the real track are made" \
        "ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i '$W/ta.ref.raw' -c:a flac '$W/ta.flac' &&
         ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i '$W/ta.ref.raw' -c:a pcm_s16le '$W/ta.wav' &&
         ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i '$W/ta.ref.raw' -c:a pcm_s16be '$W/ta.aiff' &&
         ffmpeg -v error -y -f s16le -ar 44100 -ac 2 -i '$W/ta.ref.raw' -ar 48000 -c:a flac '$W/ta48.flac'"
      for L in flac wav aiff; do
        chk "usb.sim_$L" "the hot-plug session on the $L copy" \
          "cp '$RA.DAT' '$W/ls.DAT' &&
           cp '$RA.EXT' '$W/ls.EXT' &&
           MDJ_SIM_REF='$W/ta.ref.raw' '$W/mdj_player' --sim '$W/simL_$L.raw' tests/testdata/sim_usb.txt --track '$W/ta.$L' '$W/ls.DAT' '$W/ls.EXT' --shots '$W' > '$W/simL_$L.txt' 2>&1 &&
           grep -q 'self-check ok' '$W/simL_$L.txt' &&
           [ \$(grep -c 'usb: track reopened' '$W/simL_$L.txt') = 2 ]"
      done
      chk lossless.rate "a 48 kHz FLAC plays at the right speed" \
        "printf '0 PLAY\n100000 TIME\n100100 END\n' > '$W/r48.txt' &&
         MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/sim48.raw' '$W/r48.txt' --track '$W/ta48.flac' '$W/ls.DAT' '$W/ls.EXT' --shots '$W' 2>&1 | kept | grep 'ev 100000' | sed 's/.*-> pos \([0-9]*\) .*/\1/' | awk '{ exit !(\$1 > 4752000 && \$1 < 4848000+20000) }' &&
         '$W/src_test' '$W/ta48.flac' '$W/ta.wav' | kept | grep -q 'SRC PAIR TESTS PASSED'"
    else pskip "lossless.copies, usb.sim_*, lossless.rate: lossless copies of the real track (no ffmpeg)"; fi
    chk diag.sim "the diagnostics dump" \
      "rm -rf '$W/stick/MDJ' &&
       touch '$W/stick/MDJ_DIAG' &&
       '$W/mdj_player' --sim '$W/simDG.raw' tests/testdata/sim_library.txt --stick '$W/stick' --shots '$W' > '$W/simDG.txt' 2>&1 &&
       grep -q 'diag: done' '$W/simDG.txt' &&
       [ ! -e '$W/stick/MDJ_DIAG' ] &&
       [ -e '$W/stick/MDJ/diag/0/MDJ_DIAG.done' ] &&
       for f in report.txt dmesg.txt cpuinfo.txt meminfo.txt devices.txt dev.txt sys_class.txt mounts.txt; do
         [ -s \"$W/stick/MDJ/diag/0/\$f\" ] ||
         exit 1;
       done &&
       grep -q \"library: \$LIB_TRACKS tracks\" '$W/stick/MDJ/diag/0/report.txt' &&
       [ -s '$W/diag_screen.ppm' ] &&
       '$W/mdj_player' --sim '$W/simDG2.raw' tests/testdata/sim_library.txt --stick '$W/stick' --shots '$W' 2>&1 | kept | grep -vq 'diag: writing'"
    chk cdj.sim "LOAD LOCK, CONTINUE, the end-of-track alert and the vinyl brake" \
      "rm -rf '$W/stick/MDJ' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simCDJ.raw' tests/testdata/sim_cdj.txt --stick '$W/stick' --shots '$W' > '$W/simCDJ.txt' 2>&1 &&
       [ \$(grep -c 'refused (LOAD LOCK, playing)' '$W/simCDJ.txt') = 1 ] &&
       grep -q \"sim: LOAD 134 -> '\$A_TITLE' .*: ok\" '$W/simCDJ.txt' &&
       grep -q 'end of track (play mode CONTINUE): next is' '$W/simCDJ.txt' &&
       grep -q 'end of track (play mode SINGLE)' '$W/simCDJ.txt' &&
       grep -q 'ev 22000 TIME 0 0 -> pos [0-9]* playing 0' '$W/simCDJ.txt' &&
       grep -q 'ev 25300 TIME 0 0 -> pos [0-9]* playing 1' '$W/simCDJ.txt' &&
       grep -q 'ev 25800 TIME 0 0 -> pos [0-9]* playing 0' '$W/simCDJ.txt' &&
       [ -s '$W/cdj_endalert.ppm' ] &&
       NX=\$(grep -m1 '^load: cannot open ' '$W/simCDJ.txt' | sed 's/^load: cannot open //') &&
       mkdir -p \"\$(dirname \"\$NX\")\" &&
       ln -sf '$RA.mp3' \"\$NX\" &&
       rm -rf '$W/stick/MDJ' &&
       MDJ_SIM_TRACE=1 '$W/mdj_player' --sim '$W/simCDJ2.raw' tests/testdata/sim_cdj.txt --stick '$W/stick' --shots '$W' > '$W/simCDJ2.txt' 2>&1 &&
       grep -q \"^loaded \$NX: MP3 44100 Hz\" '$W/simCDJ2.txt' &&
       grep -q 'ev 13000 TIME 0 0 -> pos [0-9]\\{5,6\\} playing 1' '$W/simCDJ2.txt' &&
       rm -f \"\$NX\""
    chk soak.real "the soak: random DJ traffic on the real track and the library" \
      "python3 -I tests/soak_run.py --real '$RL' --minutes 5 --short 3 --out '$W/soak' > '$W/soak.txt' 2>&1 &&
       grep -q '^PASSED' '$W/soak.txt'"
    chk ui.own_artwork "ui_test resolves each track's own artwork" \
      "STICK='$RL/stick' '$W/ui_test' '$RB.EXT' '$RB.DAT' '$PDB' '$W/dI.ppm' '$W/bI.ppm' | kept | grep -q 'id 179 -> ./PIONEER/Artwork/00009/a179.jpg.: decoded' &&
       STICK='$RL/stick' '$W/ui_test' '$RA.EXT' '$RA.DAT' '$PDB' '$W/dC.ppm' '$W/bC.ppm' | kept | grep -q 'id 46 -> ./PIONEER/Artwork/00003/a46.jpg.: decoded' &&
       STICK='$RL/stick' '$W/ui_test' '$RC.EXT' '$RC.DAT' '$PDB' '$W/dS.ppm' '$W/bS.ppm' | kept | grep -q 'none (placeholder)'"
  else pskip "library.sim to ui.own_artwork (75 checks): the stick-layout legs, the soak (SAFETY D4) included: MDJ_REAL has no stick/PIONEER/rekordbox/export.pdb"; fi
  chk art.real "real rekordbox artwork decodes as Pillow decodes it" \
    "python3 -I - '$W/art_test' '$RL' '$W' <<'PY3'
import sys,subprocess,math
from PIL import Image
b,d,w=sys.argv[1],sys.argv[2],sys.argv[3]; ok=True
for f in ('a46','a46_m','a179','a179_m'):
    subprocess.run([b,'decode',f'{d}/{f}.jpg',f'{w}/{f}.ppm'],check=True,capture_output=True)
    a=Image.open(f'{d}/{f}.jpg').convert('RGB'); c=Image.open(f'{w}/{f}.ppm').convert('RGB'); pa,pc=a.tobytes(),c.tobytes(); se=sum((x-y)**2 for x,y in zip(pa,pc)); p=99 if se==0 else 10*math.log10(255*255/(se/len(pa))); print(f,'%.1f dB'%p); ok&=p>=45
sys.exit(0 if ok else 1)
PY3"
  cd "$ROOT"
else
  pskip "axis.real to art.real (83 checks): real-file checks (set MDJ_REAL=dir with the three tracks' .mp3/.DAT/.EXT/.2EX and artwork)"
  # (a set MDJ_REAL that does not hold them is a failure in every run: DECISIONS Q85)
  if [ -n "${MDJ_REAL:-}" ] && [ ${#WANTED[@]} = 0 ]; then
    fail "MDJ_REAL is set, but tests/real_tracks.py did not find its three tracks (its reason under the section 5 heading" \
      "above): the real-file checks could not run"
  fi
fi

section "7. player: 32-bit (ILP32, like the ARM target)"
cd player
chk deck.x32 "deck_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/deck32' tests/deck_test.c &&
   CUE_EXT='$EXT' '$W/deck32' | kept | grep -q 'ALL DECK TESTS PASSED'"
chk rq_table.x32 "rq_table_test as 32-bit binaries, SSE and x87" \
  "$X32 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/rq32' tests/rq_table_test.c src/mp3/bit.c src/mp3/fixed.c src/mp3/huffman.c &&
   '$W/rq32' | kept | grep -q 'ALL RQ TABLE TESTS PASSED' &&
   $X32 -mcpu=i686 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/rq87' tests/rq_table_test.c src/mp3/bit.c src/mp3/fixed.c src/mp3/huffman.c &&
   '$W/rq87' | kept | grep -q 'ALL RQ TABLE TESTS PASSED'"
chk sinc_table.x32 "sinc_table_test as 32-bit binaries, SSE and x87" \
  "$X32 -Isrc -o '$W/sinc32' tests/sinc_table_test.c &&
   '$W/sinc32' | kept | grep -q 'ALL SINC TABLE TESTS PASSED' &&
   $X32 -mcpu=i686 -Isrc -o '$W/sinc87' tests/sinc_table_test.c &&
   '$W/sinc87' | kept | grep -q 'ALL SINC TABLE TESTS PASSED'"
chk sync_link.x32 "sync, link, prolink, lib and outclock tests as 32-bit binaries" \
  "$X32 -Isrc -o '$W/oc32' tests/outclock_test.c &&
   '$W/oc32' | kept | grep -q '^PASSED' &&
   $X32 -Isrc -o '$W/sync32' tests/sync_test.c &&
   '$W/sync32' | kept | grep -q '^PASSED' &&
   $X32 -Isrc -o '$W/link32' tests/link_test.c &&
   rm -rf '$W/lt32' &&
   mkdir -p '$W/lt32' &&
   timeout 120 '$W/link32' '$W/lt32' | kept | grep -q '^PASSED' &&
   $X32 -Isrc -o '$W/prolink32' tests/prolink_test.c &&
   '$W/prolink32' | kept | grep -q '^PASSED' &&
   $X32 -Isrc -o '$W/lib32' tests/lib_test.c &&
   TMPDIR='$W' '$W/lib32' '$PDB' | kept | grep -q '^PASSED'"
chk plnet.x32 "plnet_test as 32-bit binaries, with both receive-time options" \
  "$X32 -Isrc -o '$W/plnet32' tests/plnet_test.c &&
   '$W/plnet32' | kept | grep -q '^PASSED' &&
   $X32 -DMDJ_PLNET_TEST_OLD_TS -Isrc -o '$W/plnet32old' tests/plnet_test.c &&
   '$W/plnet32old' > '$W/plnet32old.txt' &&
   grep -q '^PASSED' '$W/plnet32old.txt' &&
   grep -q 'ok   its time is the kernel.s receive time' '$W/plnet32old.txt'"
chk beatclaim.x32 "beatclaim_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/beatclaim32' tests/beatclaim_test.c &&
   '$W/beatclaim32' > '$W/beatclaim32.out' &&
   grep -q '^PASSED' '$W/beatclaim32.out'"
chk transport.x32 "beatwait, decprio, rotary and transport tests as 32-bit binaries" \
  "$X32 -Isrc -o '$W/beatwait32' tests/beatwait_test.c &&
   '$W/beatwait32' > '$W/beatwait32.out' &&
   grep -q '^PASSED' '$W/beatwait32.out' &&
   $X32 -Isrc -o '$W/decprio32' tests/decprio_test.c &&
   '$W/decprio32' > '$W/decprio32.out' &&
   grep -q '^PASSED' '$W/decprio32.out' &&
   [ \$(grep -c '^  ok' '$W/decprio32.out') = 29 ] &&
   $X32 -Isrc -o '$W/rotary32' tests/rotary_test.c &&
   '$W/rotary32' > '$W/rotary32.out' &&
   grep -q '^PASSED' '$W/rotary32.out' &&
   $X32 -Isrc -o '$W/transport32' tests/transport_test.c &&
   '$W/transport32' > '$W/transport32.out' &&
   grep -q '^TRANSPORT TEST PASSED' '$W/transport32.out'"
if nice_room; then
  # needs: transport.x32
  chk decprio.shares_x32 "the decoder's share of a processor, by the 32-bit binary" "decprio_shares '$W/decprio32'"
else need "decprio.shares_x32: the decoder's share of a processor, by the 32-bit binary: start the run without nice, or with 9 at most (its two levels stand ten nice values apart); this one has $(nice)"; fi
chk scratch.x32 "scratch_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/scratch32' tests/scratch_test.c -lm && '$W/scratch32' | kept | grep -q '^PASSED'"
chk thread_stack.x32 "thread_stack_test as a 32-bit binary, with the unit's C library" \
  "$X32 -Isrc -o '$W/thread_stack32' tests/thread_stack_test.c &&
   '$W/thread_stack32' > '$W/thread_stack32.txt' &&
   grep -qx 'THREAD STACK TEST PASSED' '$W/thread_stack32.txt'"
chk mad_layers.x32 "mad_layers_test as a 32-bit binary" \
  "mkdir -p '$W/mad_layers' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mad_layers32' tests/mad_layers_test.c $MAD &&
   '$W/mad_layers32' '$W/mad_layers' > '$W/mad_layers32.txt' &&
   grep -qx 'ALL MAD LAYER TESTS PASSED' '$W/mad_layers32.txt'"
chk src.x32 "src_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/src32' tests/src_test.c $MAD &&
   TMPDIR='$W' '$W/src32' | kept | grep -q 'ALL SRC TESTS PASSED' &&
   '$W/src32' tests/testdata/synth_src.flac tests/testdata/synth_src.wav tests/testdata/synth_src24.aiff tests/testdata/synth_src.wav | kept | grep -q 'SRC PAIR TESTS PASSED'"
chk keylock.x32_splice "keylock_test as a 32-bit binary: the two tones as SoundTouch gives them" \
  "$X32 -Isrc -o '$W/kl32' tests/keylock_test.c -lm &&
   '$W/kl32' splice > '$W/kl32_splice.out' &&
   [ \$(grep -c '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/kl32_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/kl32_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   duration error' '$W/kl32_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   output pitch' '$W/kl32_splice.out') = 8 ] &&
   [ \$(grep -c '^  ok   identity SNR' '$W/kl32_splice.out') = 1 ] &&
   [ \$(grep -c '^  ok' '$W/kl32_splice.out') = 33 ] &&
   ! grep -q 'FAIL' '$W/kl32_splice.out' &&
   grep -q '^KEYLOCK SPLICE: 8 ratios, 0 failure(s)\$' '$W/kl32_splice.out' &&
   grep -q '^KEYLOCK TEST PASSED\$' '$W/kl32_splice.out' &&
   '$W/kl32' | kept | grep -q PASSED &&
   '$W/kl32' 1.0 | kept | grep -q PASSED"
chk keylock.x32 "keylock_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/kl32s' tests/keylock_test.c -lm &&
   '$W/kl32s' > '$W/kl32.out';
   sed -n '/^KEYLOCK \[1\] to \[6\] (/,/^KEYLOCK \[1\] to \[6\]: /p' '$W/kl32.out' > '$W/kl3216.txt';
   sed -n '1,/^KEYLOCK \[1\] to \[6\] (/p' '$W/kl32.out' > '$W/kl320.txt';
   [ \$(grep -c '^  ok' '$W/kl3216.txt') = 19 ] &&
   ! grep -q 'FAIL' '$W/kl3216.txt' &&
   grep -q '^KEYLOCK \[1\] to \[6\]: 0 failure(s)\$' '$W/kl3216.txt' &&
   grep -q '^  ok   duration error' '$W/kl320.txt' &&
   grep -q '^  ok   output pitch 440' '$W/kl320.txt' &&
   grep -q '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/kl320.txt' &&
   grep -q '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/kl320.txt' &&
   [ \$(grep -c '^  ok' '$W/kl320.txt') = 4 ] &&
   ! grep -q 'FAIL' '$W/kl320.txt' &&
   '$W/kl32s' 1.0 | kept | grep -q '^KEYLOCK TEST PASSED'"
chk cues.x32 "cues_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/cues32' tests/cues_test.c && '$W/cues32' '$W/cues' '$DAT' '$EXT' | kept | grep -q PASSED"
chk jog.x32 "jog_test and resample_test as 32-bit binaries" \
  "$X32 -Isrc -o '$W/jog32' tests/jog_test.c &&
   '$W/jog32' | kept | grep -q PASSED &&
   $X32 -Isrc -o '$W/rs32' tests/resample_test.c -lm &&
   '$W/rs32' | kept | grep -q PASSED"
chk ledproto.x32 "ledproto_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/ledproto32' tests/ledproto_test.c &&
   TMPDIR='$W' '$W/ledproto32' | kept | grep -q 'ALL LED PROTOCOL TESTS PASSED'"
chk audio_safety.x32 "audio_safety_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/audio_safety32' tests/audio_safety_test.c &&
   '$W/audio_safety32' > '$W/audio_safety32.out' &&
   grep -q '^PASSED' '$W/audio_safety32.out'"
chk display_safety.x32 "display_safety_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/display_safety32' tests/display_safety_test.c &&
   TMPDIR='$W' '$W/display_safety32' > '$W/display_safety32.out' &&
   grep -q '^PASSED' '$W/display_safety32.out'"
chk ladder.x32 "ladder_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/ladder32' tests/ladder_test.c &&
   TMPDIR='$W' '$W/ladder32' > '$W/ladder32.out' &&
   grep -q '^PASSED' '$W/ladder32.out'"
chk input_tool.x32 "mdj_input_test as a 32-bit binary, fed the same records" \
  "$X32 -Isrc -o '$W/mdj_input_test32' onbox/mdj_input_test.c &&
   python3 -I tests/input_tool_check.py '$W' '$W/mdj_input_test32' > '$W/input_tool32.out' &&
   grep -q '^PASSED' '$W/input_tool32.out'"
chk art.x32 "the JPEG decode as a 32-bit binary is the 64-bit one" \
  "$X32 -Isrc -o '$W/art32' tests/art_test.c &&
   '$W/art32' decode '$W/art/t_240x240_v1.jpg' '$W/a32.ppm' >/dev/null &&
   cmp -s '$W/a32.ppm' '$W/art/t_240x240_v1.jpg.ppm'"
chk parser.fuzz_x32 "the parsers' fuzz as a 32-bit binary" \
  "$X32 -Isrc -o '$W/fuzz32' tests/parser_fuzz.c &&
   TMPDIR='$W' '$W/fuzz32' '$EXT' '$DAT' '$PDB' 300 &&
   ! ls '$W' | grep -q '^parserfuzz'"
chk ui.x32 "ui_test's 32-bit pictures are the 64-bit ones" \
  "$X32 -Isrc -o '$W/ui32' tests/ui_test.c &&
   '$W/ui32' '$EXT' '$DAT' '$PDB' '$W/deck32.ppm' '$W/browse32.ppm' >/dev/null &&
   cmp -s '$W/deck32.ppm' '$W/deck.ppm' &&
   cmp -s '$W/browse32.ppm' '$W/browse.ppm'"
chk player.x32 "stream_test and the player as 32-bit binaries, the same audio" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/stream32' tests/stream_test.c $MAD &&
   '$W/stream32' tests/testdata/synth_caseD_lame.mp3 60 20 | kept | grep -q PASSED &&
   $X32 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/player32' src/mdj_player.c $MAD &&
   MDJ_SIM_REF='$W/ref.raw' '$W/player32' --sim '$W/sim32.raw' tests/testdata/sim_session.txt --shots '$W' $T3 2>&1 | kept | grep -q 'self-check ok' &&
   cmp -s '$W/sim32.raw' '$W/sim.raw'"
chk transport.sim_x32 "test player 4's session as a 32-bit binary" \
  "[ -x '$W/player32' ] &&
   MDJ_SIM_TRACE=1 '$W/player32' --shots '$W' --sim '$W/transport32.raw' tests/testdata/sim_transport.txt --unit 0x0d $T3 > '$W/transport32s.out' 2>&1 &&
   python3 -I tests/transport_check.py '$W/transport32s.out' '$W/transport32.raw' '$W/ref.raw' > '$W/transport32_check.out' &&
   grep -q '^PASSED' '$W/transport32_check.out' &&
   cmp '$W/transport32.raw' '$W/transport.raw'"
chk transport.sim_slip_x32 "the slip rules of test player 5 as a 32-bit binary" \
  "[ \$(grep -c '^  ok   CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a plain pause\\|^  ok   VINYL mode again, PLAY/PAUSE: the SLIP PAUSE as before\\|^  ok   CDJ mode, a plain pause, a 1-beat loop set on it\\|^  ok   SYNC to player 2 on a plain pause in CDJ mode, a 1-beat loop set on it, PLAY: in phase' '$W/transport32_check.out') = 4 ]"
if [ "$(id -u)" = 0 ]; then
  chk ram.long_mp3 "with every page locked a 40-minute MP3 costs no more than 1 MB over a short one" \
    "for i in \$(seq 200); do cat tests/testdata/synth_caseA.mp3; done > '$W/long.mp3' &&
     printf '0 PLAY\n2000 RAM played\n2100 END\n' > '$W/ram1.txt' &&
     '$W/player32' --mlock --sim '$W/ramS.raw' '$W/ram1.txt' --shots '$W' --track tests/testdata/synth_caseA.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ramS.txt' 2>&1 &&
     '$W/player32' --mlock --sim '$W/ramL.raw' '$W/ram1.txt' --shots '$W' --track '$W/long.mp3' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ramL.txt' 2>&1 &&
     grep -q '^mlock: on' '$W/ramS.txt' &&
     grep -q '^mlock: on' '$W/ramL.txt' &&
     grep -q '^loaded tests/testdata/synth_caseA.mp3: MP3 44100 Hz' '$W/ramS.txt' &&
     grep -q \"^loaded $W/long.mp3: MP3 44100 Hz 16-bit, 24[0-9][0-9]\\.[0-9] s\" '$W/ramL.txt' &&
     a=\$(sed -n 's/^ram: played: rss \([0-9]*\) kB.*/\1/p' '$W/ramS.txt') &&
     b=\$(sed -n 's/^ram: played: rss \([0-9]*\) kB.*/\1/p' '$W/ramL.txt') &&
     [ -n \"\$a\" ] &&
     [ -n \"\$b\" ] &&
     [ \$b -ge \$a ] &&
     [ \$((b-a)) -le 1024 ]"
  sed -n 's/^ram: played: \(.*\)/        12-second MP3: \1/p' "$W/ramS.txt" 2>/dev/null
  sed -n 's/^ram: played: \(.*\)/        40-minute MP3: \1/p' "$W/ramL.txt" 2>/dev/null
  rm -f "$W/long.mp3"
  if [ -n "${MDJ_REAL:-}" ] && [ -f "$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb" ]; then
    RL="$(readlink -f "$MDJ_REAL")"
    chk ram.sessions "with every page locked BEAT SYNC stays within 15 MB, LINK within 16" \
      "awk '\$2==\"END\"{print \$1\" RAM end\"} {print}' tests/testdata/sim_sync.txt > '$W/sync_ram.txt' &&
       awk '\$2~/^LOOP/{next} \$2==\"END\"{print \$1\" RAM end\"} {print}' tests/testdata/sim_link.txt > '$W/link_ram.txt' &&
       rm -rf '$W/ramst' '$W/ramst2' '$W/ramsv' '$W/ramlk' &&
       cp -a '$RL/stick' '$W/ramst' &&
       cp -a '$RL/stick' '$W/ramst2' &&
       cp -a '$RL/stick' '$W/ramsv' &&
       mkdir -p '$W/ramlk' &&
       '$W/player32' --mlock --sim '$W/ramA.raw' '$W/sync_ram.txt' --shots '$W/ramlk' --stick '$W/ramst' > '$W/ramA.txt' 2>&1 &&
       '$W/player32' --mlock --sim '$W/ramB.raw' '$W/link_ram.txt' --shots '$W/ramlk' --stick '$W/ramst2' --link-serve '$W/ramsv' 27215 --link-peer 27215 > '$W/ramB.txt' 2>&1 &&
       grep -q '^mlock: on' '$W/ramA.txt' &&
       grep -q '^mlock: on' '$W/ramB.txt' &&
       grep -q \"sim: LOAD 134 -> '\$A_TITLE' .*: ok\" '$W/ramA.txt' &&
       grep -q \"link: library of .*\$LIB_TRACKS tracks\" '$W/ramB.txt' &&
       grep -q 'sim: LOAD 522 .* from the LINK player: ok' '$W/ramB.txt' &&
       pa=\$(sed -n 's/^ram: end: rss [0-9]* kB, peak \([0-9]*\) kB.*/\1/p' '$W/ramA.txt') &&
       pb=\$(sed -n 's/^ram: end: rss [0-9]* kB, peak \([0-9]*\) kB.*/\1/p' '$W/ramB.txt') &&
       [ -n \"\$pa\" ] &&
       [ -n \"\$pb\" ] &&
       [ \$pa -le 15360 ] &&
       [ \$pb -le 16384 ]"
    sed -n 's/^ram: end: \(.*\)/        BEAT SYNC session: \1/p' "$W/ramA.txt" 2>/dev/null
    sed -n 's/^ram: end: \(.*\)/        LINK session: \1/p' "$W/ramB.txt" 2>/dev/null
    # that LINK session with its loop, which takes the CUE point along: so late that the point has its whole 4 s before it, 705,600 B at 44.1 kHz. That is 689 kB more than 16 MB (SAFETY D4)
    chk ram.cue_point "the same LINK session with a loop, and so with a CUE point in the track: 689 kB more, for the 4 s before that point" \
      "awk '\$2==\"LOOP\"{\$1=4700} \$2==\"END\"{print \$1\" RAM end\"} {print}' tests/testdata/sim_link.txt > '$W/cue_ram.txt' &&
       rm -rf '$W/ramst3' '$W/ramsv3' '$W/ramlk3' &&
       cp -a '$RL/stick' '$W/ramst3' &&
       cp -a '$RL/stick' '$W/ramsv3' &&
       mkdir -p '$W/ramlk3' &&
       '$W/player32' --mlock --sim '$W/ramC.raw' '$W/cue_ram.txt' --shots '$W/ramlk3' --stick '$W/ramst3' --link-serve '$W/ramsv3' 27215 --link-peer 27215 > '$W/ramC.txt' 2>&1 &&
       grep -q '^mlock: on' '$W/ramC.txt' &&
       grep -q 'sim: LOAD 522 .* from the LINK player: ok' '$W/ramC.txt' &&
       without=\$(sed -n 's/^ram: end: rss \([0-9]*\) kB.*/\1/p' '$W/ramB.txt') &&
       with=\$(sed -n 's/^ram: end: rss \([0-9]*\) kB.*/\1/p' '$W/ramC.txt') &&
       pc=\$(sed -n 's/^ram: end: rss [0-9]* kB, peak \([0-9]*\) kB.*/\1/p' '$W/ramC.txt') &&
       [ -n \"\$without\" ] &&
       [ -n \"\$with\" ] &&
       [ -n \"\$pc\" ] &&
       [ \$((with-without)) -ge 600 ] &&
       [ \$pc -le \$((16384+689)) ]"
    sed -n 's/^ram: end: \(.*\)/        LINK session, a CUE point in the track: \1/p' "$W/ramC.txt" 2>/dev/null
  else pskip "ram.sessions, ram.cue_point: the locked-RAM session budget (Addendum 54): MDJ_REAL with its stick/ layout"; fi
else pskip "ram.long_mp3, ram.sessions, ram.cue_point: the locked-RAM legs (Addendum 54): mlockall needs root, as the box runs the player"; fi
if [ "$(id -u)" = 0 ] && command -v unshare >/dev/null 2>&1 && command -v nsenter >/dev/null 2>&1 &&
   [ -n "${MDJ_REAL:-}" ] && [ -f "$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb" ]; then
  RL="$(readlink -f "$MDJ_REAL")"
  chk twoaddr.x32 "the 32-bit player with more than one address" \
    "python3 -I tests/prolink_twoaddr.py '$W/player32' '$RL/stick' '$W/pn232' > '$W/pn232.txt' 2>&1;
     grep -q '^prolink two addresses: ' '$W/pn232.txt'"
else pskip "twoaddr.x32: the 32-bit player's two-address network session (FINDINGS Addendum 60): two network namespaces need root, unshare and nsenter, and MDJ_REAL's stick"; fi
if [ -n "${MDJ_REAL:-}" ] && [ -f "$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb" ]; then
  RL="$(readlink -f "$MDJ_REAL")"
  chk mdj900.x32 "the MDJ-900's buttons and the directions as 32-bit binaries" \
    "rm -rf '$W/stick90032' &&
     cp -a '$RL/stick' '$W/stick90032' &&
     python3 -I tests/mdj900_check.py --prepare '$W/stick90032' '$RL/stick' &&
     MDJ_SIM_TRACE=1 '$W/player32' --sim '$W/sim90032.raw' tests/testdata/sim_900.txt --shots '$W' --save-cues --unit 0x05 --stick '$W/stick90032' > '$W/sim90032.out' 2>&1 &&
     python3 -I tests/mdj900_check.py '$W/sim90032.out' '$W/stick90032/MDJ/mdj_settings.txt' &&
     cmp '$W/sim90032.raw' '$W/sim900.raw' &&
     rm -rf '$W/stickD32' &&
     mkdir -p '$W/dirs321' '$W/dirs322' &&
     cp -a '$RL/stick' '$W/stickD32' &&
     printf 'BROWSE_DIR=1\r\nJOG_DIR=-1\r\n' > '$W/stickD32/MDJ_KEYMAP.txt' &&
     '$W/player32' --sim '$W/dirs321/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirs321' --unit 0x0d --stick '$W/stickD32' > '$W/dirs321/log' 2>&1 &&
     '$W/player32' --sim '$W/dirs322/a.raw' tests/testdata/sim_dirs_rev.txt --shots '$W/dirs322' --unit 0x0d --stick '$W/stickD0' > '$W/dirs322/log' 2>&1 &&
     cmp '$W/dirs321/a.raw' '$W/dirs1/a.raw' &&
     cmp '$W/dirs322/a.raw' '$W/dirs2/a.raw' &&
     cmp '$W/dirs321/dirs.ppm' '$W/dirs1/dirs.ppm' &&
     cmp '$W/dirs322/dirs.ppm' '$W/dirs2/dirs.ppm'"
  chk frames.x32 "the screen's copy and the LEDs as 32-bit binaries" \
    "rm -rf '$W/stickFR32' &&
     cp -a '$RL/stick' '$W/stickFR32' &&
     MDJ_SIM_FPS=25 '$W/player32' --sim '$W/simFR32.raw' tests/testdata/sim_frames.txt --shots '$W' --unit 0x0d --stick '$W/stickFR32' > '$W/frames32.out' 2>&1 &&
     python3 -I tests/frames_check.py '$W/frames32.out' | kept | grep -q '^PASSED' &&
     rm -rf '$W/stickLE32' '$W/servedLE32' &&
     cp -a '$RL/stick' '$W/stickLE32' &&
     cp -a '$RL/stick' '$W/servedLE32' &&
     MDJ_SIM_TRACE=1 '$W/player32' --sim '$W/simLE32.raw' tests/testdata/sim_leds.txt --shots '$W' --unit 0x0d --stick '$W/stickLE32' --link-serve '$W/servedLE32' 27223 --link-peer 27223 > '$W/leds32.out' 2>&1 &&
     python3 -I tests/leds_check.py '$W/leds32.out' | kept | grep -q '^PASSED' &&
     [ \"\$(grep '^sim: leds ' '$W/leds32.out')\" = \"\$(grep '^sim: leds ' '$W/leds.out')\" ]"
  chk rotary.sim_x32 "the BROWSE knob's false counts as 32-bit binaries" \
    "rm -rf '$W/stickR32' &&
     mkdir -p '$W/rot32' &&
     cp -a '$RL/stick' '$W/stickR32' &&
     '$W/player32' --sim '$W/rot32/a.raw' tests/testdata/sim_rotary.txt --shots '$W/rot32' --unit 0x0d --stick '$W/stickR32' > '$W/rot32/log' 2>&1 &&
     cmp '$W/rot32/rot_b.ppm' '$W/rot1/rot_b.ppm' &&
     cmp '$W/rot32/rot_a.ppm' '$W/rot1/rot_a.ppm'"
else pskip "mdj900.x32, frames.x32, rotary.sim_x32: the MDJ-900's buttons as 32-bit binaries (test player part B): MDJ_REAL with its stick/ layout"; fi

section "8. ARMv5 binaries under qemu-arm"
# whether a trivial static ARM binary runs here. If not, no ARM check can run: a failure in a release run, a skip in a
# development run. A test that fails while this one runs is a failure of that test, never a skip (Addendum 45)
printf 'int main(void){return 0;}\n' > "$W/true.c"
$ARM -o "$W/arm/true.armv5" "$W/true.c" 2>/dev/null
QEMU_OK=0
command -v qemu-arm-static >/dev/null 2>&1 && qemu-arm-static "$W/arm/true.armv5" >/dev/null 2>&1 && QEMU_OK=1
if [ $QEMU_OK = 0 ]; then
  need "jog.arm to stacks.real (48 checks): qemu-arm-static cannot run a static ARM binary here: the ARM legs (the image's probe, player, netd; hatch/stick/ledproto as compiled for the unit) did not run"
else
  chk jog.arm "jog_test, resample_test and the JPEG decode as compiled for the unit" \
    "qemu-arm-static '$W/arm/jog_test.armv5' | kept | grep -q PASSED &&
     qemu-arm-static '$W/arm/resample_test.armv5' | kept | grep -q PASSED &&
     qemu-arm-static '$W/arm/art_test.armv5' decode '$W/art/t_240x240_v1.jpg' '$W/aarm.ppm' >/dev/null &&
     cmp -s '$W/aarm.ppm' '$W/art/t_240x240_v1.jpg.ppm'"
  chk probe.arm "the image's mdj_probe runs with 0 failures" \
    "qemu-arm-static '$W/arm/mdj_probe.armv5' | kept | grep -q 'done: 0 fail'"
  chk probe.arm_one_cpu "the image's mdj_probe on one CPU" \
    "python3 -I tests/probe_tick_test.py --arm '$W/arm/mdj_probe.armv5' > '$W/ptick_arm.txt' 2>&1 &&
     grep -qxF 'PROBE TICK TEST PASSED: 10 of 10 checks (--arm)' '$W/ptick_arm.txt'"
  chk probe.arm926 "the image's mdj_probe as an ARM926 on one CPU" \
    "python3 -I tests/probe_tick_test.py --arm926 '$W/arm/mdj_probe.armv5' > '$W/ptick_arm926.txt' 2>&1 &&
     grep -qxF 'PROBE TICK TEST PASSED: 4 of 4 checks (--arm926)' '$W/ptick_arm926.txt'"
  chk mysetting.arm "mysetting_test as compiled for the unit" \
    "(cd tests && qemu-arm-static '$W/arm/mysetting_test.armv5') | kept | grep -q '^PASSED'"
  # has to have: root
  chk hatch.arm "hatch_test and stick_test as compiled for the unit" \
    "qemu-arm-static '$W/arm/hatch_test.armv5' | kept | grep -q 'ALL HATCH TESTS PASSED' &&
     qemu-arm-static '$W/arm/stick_test.armv5' | kept | grep -qx 'ALL STICK TESTS PASSED: 0 failure(s)'"
  chk ledproto.arm "ledproto_test as compiled for the unit" \
    "TMPDIR='$W' qemu-arm-static '$W/arm/ledproto_test.armv5' | kept | grep -q 'ALL LED PROTOCOL TESTS PASSED'"
  chk audio_safety.arm "audio_safety_test as compiled for the unit" \
    "qemu-arm-static '$W/arm/audio_safety_test.armv5' > '$W/arm/audio_safety_test.out' &&
     grep -q '^PASSED' '$W/arm/audio_safety_test.out'"
  chk display_safety.arm "display_safety_test as compiled for the unit" \
    "TMPDIR='$W' qemu-arm-static '$W/arm/display_safety_test.armv5' > '$W/arm/display_safety_test.out' &&
     grep -q '^PASSED' '$W/arm/display_safety_test.out'"
  chk ladder.arm "ladder_test as compiled for the unit" \
    "TMPDIR='$W' qemu-arm-static '$W/arm/ladder_test.armv5' > '$W/arm/ladder_test.out' &&
     grep -q '^PASSED' '$W/arm/ladder_test.out'"
  chk input_tool.arm "the image's mdj_input_test, fed the same records" \
    "python3 -I tests/input_tool_check.py '$W' qemu-arm-static '$W/arm/mdj_input_test.armv5' > '$W/arm/input_tool.out' &&
     grep -q '^PASSED' '$W/arm/input_tool.out'"
  chk netd.arm "the image's mdj_netd answers as the host build does" \
    "python3 -I tests/netd_test.py '$W/mdj_netd' --arm '$W/arm/mdj_netd.armv5' | kept | grep -q 'ALL NETD TESTS PASSED'"
  chk src.arm "src_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/src_test.armv5' tests/src_test.c $MAD src/atomics_mt.c &&
     TMPDIR='$W' qemu-arm-static '$W/arm/src_test.armv5' | kept | grep -q 'ALL SRC TESTS PASSED' &&
     qemu-arm-static '$W/arm/src_test.armv5' tests/testdata/synth_src.flac tests/testdata/synth_src.wav tests/testdata/synth_src24.aiff tests/testdata/synth_src.wav | kept | grep -q 'SRC PAIR TESTS PASSED'"
  chk sync_link.arm "sync, link, prolink, plnet, lib and outclock tests as compiled for the unit" \
    "qemu-arm-static '$W/arm/outclock_test.armv5' | kept | grep -q '^PASSED' &&
     qemu-arm-static '$W/arm/sync_test.armv5' | kept | grep -q '^PASSED' &&
     rm -rf '$W/lta' &&
     mkdir -p '$W/lta' &&
     timeout 240 qemu-arm-static '$W/arm/link_test.armv5' '$W/lta' | kept | grep -q '^PASSED' &&
     qemu-arm-static '$W/arm/prolink_test.armv5' | kept | grep -q '^PASSED' &&
     qemu-arm-static '$W/arm/plnet_test.armv5' --no-timing | kept | grep -q '^PASSED' &&
     TMPDIR='$W' qemu-arm-static '$W/arm/lib_test.armv5' '$PDB' | kept | grep -q '^PASSED'"
  chk beatclaim.arm "beatclaim_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/beatclaim_test.armv5' tests/beatclaim_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/beatclaim_test.armv5' > '$W/arm/beatclaim_test.out' &&
     grep -q '^PASSED' '$W/arm/beatclaim_test.out'"
  chk transport.arm "beatwait, decprio, rotary and transport tests as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/beatwait_test.armv5' tests/beatwait_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/beatwait_test.armv5' --no-timing > '$W/arm/beatwait_test.out' &&
     grep -q '^PASSED' '$W/arm/beatwait_test.out' &&
     $ARM -Isrc -o '$W/arm/decprio_test.armv5' tests/decprio_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/decprio_test.armv5' > '$W/arm/decprio_test.out' &&
     grep -q '^PASSED' '$W/arm/decprio_test.out' &&
     [ \$(grep -c '^  ok' '$W/arm/decprio_test.out') = 29 ] &&
     $ARM -Isrc -o '$W/arm/rotary_test.armv5' tests/rotary_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/rotary_test.armv5' > '$W/arm/rotary_test.out' &&
     grep -q '^PASSED' '$W/arm/rotary_test.out' &&
     $ARM -Isrc -o '$W/arm/transport_test.armv5' tests/transport_test.c src/atomics_mt.c -lm &&
     qemu-arm-static '$W/arm/transport_test.armv5' > '$W/arm/transport_test.out' &&
     grep -q '^TRANSPORT TEST PASSED' '$W/arm/transport_test.out'"
  if nice_room; then
    # needs: transport.arm
    chk decprio.shares_arm "the decoder's share of a processor, as compiled for the unit" "decprio_shares qemu-arm-static '$W/arm/decprio_test.armv5'"
  else need "decprio.shares_arm: the decoder's share of a processor, as compiled for the unit: start the run without nice, or with 9 at most (its two levels stand ten nice values apart); this one has $(nice)"; fi
  chk transport.sim_arm "test player 4's session through the image's player" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/mp3dump.armv5' '$W/mp3dump.c' $MAD src/atomics_mt.c &&
     qemu-arm-static '$W/arm/mp3dump.armv5' tests/testdata/synth_caseD_lame.mp3 '$W/refARM.raw' &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --shots '$W' --sim '$W/transportA.raw' tests/testdata/sim_transport.txt --unit 0x0d $T3 > '$W/transportA.out' 2>&1 &&
     python3 -I tests/transport_check.py '$W/transportA.out' '$W/transportA.raw' '$W/refARM.raw' > '$W/transportA_check.out' &&
     grep -q '^PASSED' '$W/transportA_check.out'"
  chk transport.sim_slip_arm "the slip rules of test player 5 through the image's player" \
    "[ \$(grep -c '^  ok   CDJ mode (VINYL pressed), SLIP on, PLAY/PAUSE: a plain pause\\|^  ok   VINYL mode again, PLAY/PAUSE: the SLIP PAUSE as before\\|^  ok   CDJ mode, a plain pause, a 1-beat loop set on it\\|^  ok   SYNC to player 2 on a plain pause in CDJ mode, a 1-beat loop set on it, PLAY: in phase' '$W/transportA_check.out') = 4 ]"
  chk keylock.arm "keylock_test as compiled for the unit" \
    "qemu-arm-static '$W/arm/keylock_test.armv5' > '$W/arm/kl.out';
     sed -n '/^KEYLOCK \[1\] to \[6\] (/,/^KEYLOCK \[1\] to \[6\]: /p' '$W/arm/kl.out' > '$W/arm/kl16.txt';
     sed -n '1,/^KEYLOCK \[1\] to \[6\] (/p' '$W/arm/kl.out' > '$W/arm/kl0.txt';
     [ \$(grep -c '^  ok' '$W/arm/kl16.txt') = 19 ] &&
     ! grep -q 'FAIL' '$W/arm/kl16.txt' &&
     grep -q '^KEYLOCK \[1\] to \[6\]: 0 failure(s)\$' '$W/arm/kl16.txt' &&
     grep -q '^  ok   duration error' '$W/arm/kl0.txt' &&
     grep -q '^  ok   output pitch 440' '$W/arm/kl0.txt' &&
     grep -q '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/arm/kl0.txt' &&
     grep -q '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/arm/kl0.txt' &&
     [ \$(grep -c '^  ok' '$W/arm/kl0.txt') = 4 ] &&
     ! grep -q 'FAIL' '$W/arm/kl0.txt' &&
     qemu-arm-static '$W/arm/keylock_test.armv5' 1.0 | kept | grep -q '^KEYLOCK TEST PASSED' &&
     qemu-arm-static '$W/arm/keylock_test.armv5' splice > '$W/arm/kl_splice.out' &&
     [ \$(grep -c '^  ok   the two tones out bit for bit as SoundTouch 2.4.1 gives them: ' '$W/arm/kl_splice.out') = 8 ] &&
     [ \$(grep -c '^  ok   splice artefacts: worst 0.5 s block SNR .* at its measured level (>= ' '$W/arm/kl_splice.out') = 8 ] &&
     [ \$(grep -c '^  ok   duration error' '$W/arm/kl_splice.out') = 8 ] &&
     [ \$(grep -c '^  ok   output pitch' '$W/arm/kl_splice.out') = 8 ] &&
     [ \$(grep -c '^  ok   identity SNR' '$W/arm/kl_splice.out') = 1 ] &&
     [ \$(grep -c '^  ok' '$W/arm/kl_splice.out') = 33 ] &&
     ! grep -q 'FAIL' '$W/arm/kl_splice.out' &&
     grep -q '^KEYLOCK SPLICE: 8 ratios, 0 failure(s)\$' '$W/arm/kl_splice.out' &&
     grep -q '^KEYLOCK TEST PASSED\$' '$W/arm/kl_splice.out'"
  chk atomics.arm "the player's __sync helpers are atomic" \
    "timeout 300 qemu-arm-static '$W/arm/atomics_test.armv5' | kept | grep -q 'ALL ATOMICS TESTS PASSED'"
  chk rq_table.arm "the requantization table as the unit computes it" \
    "qemu-arm-static '$W/arm/rq_table_test.armv5' | kept | grep -q 'ALL RQ TABLE TESTS PASSED'"
  chk crc_table.arm "the CRC tables as the unit computes them" \
    "qemu-arm-static '$W/arm/crc_table_test.armv5' | kept | grep -q 'ALL CRC TABLE TESTS PASSED'"
  chk sinc_table.arm "the sinc banks as the unit makes them" \
    "qemu-arm-static '$W/arm/sinc_table_test.armv5' | kept | grep -q 'ALL SINC TABLE TESTS PASSED'"
  chk bigfont.arm "bigfont_test as compiled for the unit" \
    "qemu-arm-static '$W/arm/bigfont_test.armv5' | kept | grep -q '^PASSED: 0 failure'"
  chk scratch.arm "scratch_test as compiled for the unit" \
    "qemu-arm-static '$W/arm/scratch_test.armv5' | kept | grep -q '^PASSED'"
  chk thread_stack.arm "thread_stack_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/thread_stack_test.armv5' tests/thread_stack_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/thread_stack_test.armv5' > '$W/arm/thread_stack.txt' &&
     grep -qx 'THREAD STACK TEST PASSED' '$W/arm/thread_stack.txt'"
  chk mad_layers.arm "mad_layers_test as compiled for the unit" \
    "mkdir -p '$W/mad_layers' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/mad_layers_test.armv5' tests/mad_layers_test.c $MAD src/atomics_mt.c -lm &&
     qemu-arm-static '$W/arm/mad_layers_test.armv5' '$W/mad_layers' > '$W/arm/mad_layers.txt' &&
     grep -qx 'ALL MAD LAYER TESTS PASSED' '$W/arm/mad_layers.txt'"
  chk deck.arm "deck_test, cues_test and stream_test as compiled for the unit" \
    "CUE_EXT='$EXT' qemu-arm-static '$W/arm/deck_test.armv5' | kept | grep -q 'ALL DECK TESTS PASSED' &&
     qemu-arm-static '$W/arm/cues_test.armv5' '$W/cues' '$DAT' '$EXT' | kept | grep -q PASSED &&
     qemu-arm-static '$W/arm/stream_test.armv5' tests/testdata/synth_caseD_lame.mp3 8 3 | kept | grep -q PASSED"
  chk player.arm "the image's player checks itself against the ARM decode" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/mp3dump.armv5' '$W/mp3dump.c' $MAD src/atomics_mt.c &&
     qemu-arm-static '$W/arm/mp3dump.armv5' tests/testdata/synth_caseD_lame.mp3 '$W/refARM.raw' &&
     MDJ_SIM_REF='$W/refARM.raw' qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/simARM.raw' tests/testdata/sim_session.txt --shots '$W' --jog '$W/jogARM.bin' 0x01 $T3 2>&1 | kept | grep -q 'self-check ok' &&
     cmp -s '$W/jogARM.bin' '$W/jog_frames.bin'"
  chk stacks.mp3 "the threads' stacks in the MP3 session stay under half" \
    "$PLAYER_ARM_C -DHAVE_CONFIG_H -Isrc/mp3 -include tests/stack_paint.h -c -o '$W/pstk.o' src/mdj_player.c &&
     $PLAYER_ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/player_stk.armv5' '$W/pstk.o' $MAD src/atomics_mt.c -lpthread &&
     qemu-arm-static '$W/arm/player_stk.armv5' --sim '$W/stk1.raw' tests/testdata/sim_session.txt --shots '$W' $T3 > '$W/stk1.log' 2>&1 &&
     grep -q '^loaded tests/testdata/synth_caseD_lame.mp3: MP3' '$W/stk1.log' &&
     grep '^stack:' '$W/stk1.log' > '$W/stk1.txt' &&
     [ \$(wc -l < '$W/stk1.txt') = 1 ] &&
     awk '{for(i=1;i<NF;i++) if(\$(i+1)~/^B,?\$/&&\$i+0>131072) bad=1} END{exit bad}' '$W/stk1.txt' &&
     [ \$(sed -n 's/^stack: main \([0-9]*\) B.*/\1/p' '$W/stk1.txt') -gt 16384 ]"
  sed 's/^/        /' "$W/stk1.txt" 2>/dev/null
  chk stacks.save "a save's stack stays under half" \
    "rm -rf '$W/stk6' &&
     mkdir -p '$W/stk6' &&
     $PLAYER_ARM_C -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -include tests/stack_paint.h -c -o '$W/pstk6.o' tests/savesync_test.c &&
     $PLAYER_ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/savesync_stk.armv5' '$W/pstk6.o' $MAD src/atomics_mt.c -lpthread &&
     qemu-arm-static '$W/arm/savesync_stk.armv5' '$W/stk6' master > '$W/stk6.log' 2>&1 &&
     grep -q '^PASSED' '$W/stk6.log' &&
     grep '^stack:' '$W/stk6/savesync.log' > '$W/stk6.txt' &&
     [ \$(sed -n 's/.*app_save_job#[0-9]* \([0-9]*\) B.*/\1/p' '$W/stk6.txt') -gt 16384 ] &&
     awk '{for(i=1;i<NF;i++) if(\$(i+1)~/^B,?\$/&&\$i+0>131072) bad=1} END{exit bad}' '$W/stk6.txt'"
  sed 's/^/        /' "$W/stk6.txt" 2>/dev/null
  chk stacks.beat_thread "the beat thread's stack stays under half" \
    "$ARM -Isrc -include tests/stack_paint.h -o '$W/arm/plnet_stk.armv5' tests/plnet_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/plnet_stk.armv5' --no-timing > '$W/stk5.log' 2>&1 &&
     grep -q '^PASSED' '$W/stk5.log' &&
     grep '^stack:' '$W/stk5.log' > '$W/stk5.txt' &&
     grep -q 'mdj_plnet_beat_thread#' '$W/stk5.txt' &&
     awk '{for(i=1;i<NF;i++) if(\$(i+1)~/^B,?\$/&&\$i+0>131072) bad=1} END{exit bad}' '$W/stk5.txt'"
  sed 's/^/        /' "$W/stk5.txt" 2>/dev/null
  if [ -n "${MDJ_REAL:-}" ] && [ -n "$RB" ]; then
    RL="$(readlink -f "$MDJ_REAL")"
    chk player.real_arm "the real-track session through the image's player" \
      "qemu-arm-static '$W/arm/mp3dump.armv5' '$RB.mp3' '$W/tbARM.raw' &&
       MDJ_SIM_REF='$W/tbARM.raw' qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/simRA.raw' tests/testdata/sim_real.txt --shots '$W' --track '$RB.mp3' '$RB.DAT' '$RB.EXT' 2>&1 | kept | grep -q 'self-check ok' &&
       $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/mp3seek.armv5' tests/mp3seek_test.c $MAD src/atomics_mt.c &&
       qemu-arm-static '$W/arm/mp3seek.armv5' '$RB.mp3' | kept | grep -q PASSED"
    chk mdj900.arm "the MDJ-900's buttons and the directions through the image's player" \
      "rm -rf '$W/stick900A' &&
       cp -a '$RL/stick' '$W/stick900A' &&
       python3 -I tests/mdj900_check.py --prepare '$W/stick900A' '$RL/stick' &&
       MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/sim900A.raw' tests/testdata/sim_900.txt --shots '$W' --save-cues --unit 0x05 --stick '$W/stick900A' > '$W/sim900A.out' 2>&1 &&
       python3 -I tests/mdj900_check.py '$W/sim900A.out' '$W/stick900A/MDJ/mdj_settings.txt' &&
       rm -rf '$W/stickDA0' '$W/stickDA1' &&
       mkdir -p '$W/dirsA0' '$W/dirsA1' '$W/dirsA2' &&
       cp -a '$RL/stick' '$W/stickDA0' &&
       cp -a '$RL/stick' '$W/stickDA1' &&
       printf 'BROWSE_DIR=1\r\nJOG_DIR=-1\r\n' > '$W/stickDA1/MDJ_KEYMAP.txt' &&
       qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/dirsA0/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirsA0' --unit 0x0d --stick '$W/stickDA0' > '$W/dirsA0/log' 2>&1 &&
       qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/dirsA1/a.raw' tests/testdata/sim_dirs.txt --shots '$W/dirsA1' --unit 0x0d --stick '$W/stickDA1' > '$W/dirsA1/log' 2>&1 &&
       qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/dirsA2/a.raw' tests/testdata/sim_dirs_rev.txt --shots '$W/dirsA2' --unit 0x0d --stick '$W/stickDA0' > '$W/dirsA2/log' 2>&1 &&
       grep -qx 'keymap overrides: 2' '$W/dirsA1/log' &&
       cmp '$W/dirsA1/a.raw' '$W/dirsA2/a.raw' &&
       cmp '$W/dirsA1/dirs.ppm' '$W/dirsA2/dirs.ppm' &&
       ! cmp -s '$W/dirsA0/a.raw' '$W/dirsA1/a.raw' &&
       ! cmp -s '$W/dirsA0/dirs.ppm' '$W/dirsA1/dirs.ppm'"
    chk rotary.sim_arm "the BROWSE knob's false counts through the image's player" \
      "rm -rf '$W/stickRA' &&
       mkdir -p '$W/rotA' &&
       cp -a '$RL/stick' '$W/stickRA' &&
       qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/rotA/a.raw' tests/testdata/sim_rotary.txt --shots '$W/rotA' --unit 0x0d --stick '$W/stickRA' > '$W/rotA/log' 2>&1 &&
       cmp '$W/rotA/rot_b.ppm' '$W/rot1/rot_b.ppm' &&
       cmp '$W/rotA/rot_a.ppm' '$W/rot1/rot_a.ppm'"
    chk frames.arm "the screen's copy and the LEDs through the image's player" \
      "rm -rf '$W/stickFRA' &&
       cp -a '$RL/stick' '$W/stickFRA' &&
       MDJ_SIM_FPS=25 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/simFRA.raw' tests/testdata/sim_frames.txt --shots '$W' --unit 0x0d --stick '$W/stickFRA' > '$W/framesA.out' 2>&1 &&
       python3 -I tests/frames_check.py '$W/framesA.out' | kept | grep -q '^PASSED' &&
       rm -rf '$W/stickLEA' '$W/servedLEA' &&
       cp -a '$RL/stick' '$W/stickLEA' &&
       cp -a '$RL/stick' '$W/servedLEA' &&
       MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/simLEA.raw' tests/testdata/sim_leds.txt --shots '$W' --unit 0x0d --stick '$W/stickLEA' --link-serve '$W/servedLEA' 27224 --link-peer 27224 > '$W/ledsA.out' 2>&1 &&
       python3 -I tests/leds_check.py '$W/ledsA.out' | kept | grep -q '^PASSED' &&
       [ \"\$(grep '^sim: leds ' '$W/ledsA.out')\" = \"\$(grep '^sim: leds ' '$W/leds.out')\" ]"
    chk replace.order "each replace on the stick, in the order a pull cannot break" \
      "rm -rf '$W/stickRP' &&
       cp -a '$RL/stick' '$W/stickRP' &&
       rm -rf '$W/stickRP/MDJ' &&
       mkdir -p '$W/stickRP/MDJ' &&
       printf 'zoom=1\n' > '$W/stickRP/MDJ/mdj_settings.txt' &&
       qemu-arm-static -strace -D '$W/replace.strace' '$W/arm/mdj_player.armv5' --sim '$W/simRP.raw' tests/testdata/sim_replace.txt --shots '$W' --save-cues --stick '$W/stickRP' > '$W/simRP.txt' 2>&1 &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simRP.txt' &&
       python3 -I tests/replace_order.py '$W/replace.strace' --expect 3 > '$W/replace.txt' &&
       grep -q '^replace order: 3 rename(s) checked, 2 of them the cue pair.s: ok\$' '$W/replace.txt'"
    chk replace.new_folder "the same on a stick without MDJ/" \
      "rm -rf '$W/stickMN' &&
       cp -a '$RL/stick' '$W/stickMN' &&
       rm -rf '$W/stickMN/MDJ' &&
       printf 'zoom=1\n' > '$W/settingsMN.txt' &&
       qemu-arm-static -strace -D '$W/mdjnew.strace' '$W/arm/mdj_player.armv5' --sim '$W/simMN.raw' tests/testdata/sim_replace.txt --shots '$W' --save-cues --settings '$W/settingsMN.txt' --stick '$W/stickMN' > '$W/simMN.txt' 2>&1 &&
       grep -q 'sim: 1 cue write(s), 0 error(s)' '$W/simMN.txt' &&
       [ -d '$W/stickMN/MDJ' ] &&
       python3 -I tests/replace_order.py '$W/mdjnew.strace' --mdj-new > '$W/mdjnew.txt' &&
       grep -q '^replace order: [0-9]* rename(s) checked, 2 of them the cue pair.s: ok\$' '$W/mdjnew.txt'"
    chk replace.settings "the settings' save on a stick without MDJ/" \
      "rm -rf '$W/stickMS' &&
       cp -a '$RL/stick' '$W/stickMS' &&
       rm -rf '$W/stickMS/MDJ' &&
       qemu-arm-static -strace -D '$W/mdjset.strace' '$W/arm/mdj_player.armv5' --sim '$W/simMS.raw' tests/testdata/sim_settings_new.txt --shots '$W' --stick '$W/stickMS' > '$W/simMS.txt' 2>&1 &&
       [ -s '$W/stickMS/MDJ/mdj_settings.txt' ] &&
       python3 -I tests/replace_order.py '$W/mdjset.strace' --mdj-new --expect 1 > '$W/mdjset.txt' &&
       grep -q '^replace order: 1 rename(s) checked, 0 of them the cue pair.s: ok\$' '$W/mdjset.txt' &&
       grep -q '^replace order: 1 first save(s)\$' '$W/mdjset.txt'"
    chk replace.diag_new "the diagnostics' new folders are durable before anything is made in them" \
      "rm -rf '$W/stickDA' &&
       cp -a '$RL/stick' '$W/stickDA' &&
       rm -rf '$W/stickDA/MDJ' &&
       : > '$W/stickDA/MDJ_DIAG' &&
       qemu-arm-static -strace -D '$W/diagA.strace' '$W/arm/mdj_player.armv5' --sim '$W/simDA.raw' tests/testdata/sim_diag.txt --shots '$W' --stick '$W/stickDA' > '$W/simDA.txt' 2>&1 &&
       [ -d '$W/stickDA/MDJ/diag/0' ] &&
       python3 -I tests/replace_order.py '$W/diagA.strace' --diag > '$W/diagA.txt' &&
       grep -q '^replace order: 0 rename(s) checked, 0 of them the cue pair.s: ok$' '$W/diagA.txt'"
    chk replace.diag_folder "the same with MDJ/ already there" \
      "rm -rf '$W/stickDC' &&
       cp -a '$RL/stick' '$W/stickDC' &&
       rm -rf '$W/stickDC/MDJ' &&
       mkdir -p '$W/stickDC/MDJ' &&
       printf 'zoom=1\n' > '$W/stickDC/MDJ/mdj_settings.txt' &&
       : > '$W/stickDC/MDJ_DIAG' &&
       qemu-arm-static -strace -D '$W/diagC.strace' '$W/arm/mdj_player.armv5' --sim '$W/simDC.raw' tests/testdata/sim_diag.txt --shots '$W' --stick '$W/stickDC' > '$W/simDC.txt' 2>&1 &&
       [ -d '$W/stickDC/MDJ/diag/0' ] &&
       python3 -I tests/replace_order.py '$W/diagC.strace' --diag > '$W/diagC.txt' &&
       grep -q '^replace order: 0 rename(s) checked, 0 of them the cue pair.s: ok$' '$W/diagC.txt'"
    chk replace.diag_second "the same with an earlier session's folder" \
      "rm -rf '$W/stickDB' &&
       cp -a '$RL/stick' '$W/stickDB' &&
       rm -rf '$W/stickDB/MDJ' &&
       mkdir -p '$W/stickDB/MDJ/diag/0' &&
       : > '$W/stickDB/MDJ/diag/0/MDJ_DIAG.done' &&
       : > '$W/stickDB/MDJ_DIAG' &&
       qemu-arm-static -strace -D '$W/diagB.strace' '$W/arm/mdj_player.armv5' --sim '$W/simDB.raw' tests/testdata/sim_diag.txt --shots '$W' --stick '$W/stickDB' > '$W/simDB.txt' 2>&1 &&
       [ -d '$W/stickDB/MDJ/diag/1' ] &&
       python3 -I tests/replace_order.py '$W/diagB.strace' --diag > '$W/diagB.txt' &&
       grep -q '^replace order: 0 rename(s) checked, 0 of them the cue pair.s: ok$' '$W/diagB.txt'"
    chk stickwrite.arm "the stick write paths as compiled for the unit" \
      "rm -rf '$W/swtA' &&
       mkdir -p '$W/swtA/stick/PIONEER/rekordbox' '$W/swtA/w' &&
       ln -s '$RL/stick/PIONEER/rekordbox/export.pdb' '$W/swtA/stick/PIONEER/rekordbox/export.pdb' &&
       $ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/stickwrite.armv5' tests/stickwrite_test.c $MAD src/atomics_mt.c -lpthread &&
       qemu-arm-static '$W/arm/stickwrite.armv5' '$W/swtA/stick' '$W/swtA/w' '$W/swtA/arm.log' > '$W/swtA/arm.out' 2>&1 &&
       grep -q '^PASSED$' '$W/swtA/arm.out'"
    if [ -f "$W/pl_packets.txt" ]; then
      chk prolink.captures_arm "the real Pro DJ Link captures as compiled for the unit" \
        "qemu-arm-static '$W/arm/prolink_test.armv5' '$W/pl_packets.txt' | kept | grep -q '^PASSED' &&
         qemu-arm-static '$W/arm/sync_test.armv5' '$W/pl_packets.txt' > '$W/syncrepA.txt' &&
         grep -q '^PASSED' '$W/syncrepA.txt' &&
         grep -q '^  ok   in every status the real player 2 sent, our MASTER and Mh were the same (224 statuses)' '$W/syncrepA.txt'"
    else pskip "prolink.captures_arm: ARMv5 replay of the real Pro DJ Link captures (Addendum 55): section 6 made no packet list (MDJ_REAL/prolink)"; fi
    if [ "$(id -u)" = 0 ] && command -v unshare >/dev/null 2>&1 && command -v nsenter >/dev/null 2>&1; then
      chk prolink_net.arm "the image's player on a real network" \
        "python3 -I tests/prolink_interop.py --arm '$W/arm/mdj_player.armv5' '$RL/stick' '$W/pniA' > '$W/pniA.txt' 2>&1;
         grep -q '^prolink interop (ARMv5 under qemu-arm' '$W/pniA.txt' &&
         [ -s '$W/pniA/net.strace' ]"
      # needs: prolink_net.arm
      chk prolink_net.waits_arm "the beat thread's waits in that session" \
        "grep -Eq '^sim: beat thread: .*its waits ended: [1-9][0-9]* by a post, [1-9][0-9]* at their time, 0 early, 0 failed\$' '$W/pniA/net.out'"
    else pskip "prolink_net.arm, prolink_net.waits_arm: ARMv5 Pro DJ Link network session (Addendum 55): two network namespaces need root, unshare and nsenter"; fi
    if [ "$(id -u)" = 0 ] && command -v unshare >/dev/null 2>&1 && command -v nsenter >/dev/null 2>&1; then
      chk twoaddr.arm "the image's player with more than one address" \
        "python3 -I tests/prolink_twoaddr.py --arm '$W/arm/mdj_player.armv5' '$RL/stick' '$W/pn2A' > '$W/pn2A.txt' 2>&1;
         grep -q '^prolink two addresses: ' '$W/pn2A.txt'"
    else pskip "twoaddr.arm: ARMv5 two-address network session (FINDINGS Addendum 60): two network namespaces need root, unshare and nsenter"; fi
    PNX=""
    [ -s "$W/pniA/net.strace" ] && PNX="--extra prolink_net=$W/pniA/net.strace"
    # needs: prolink_net.arm
    chk syscall_audit.arm "every system call of the shipped binaries is in Linux 2.6.31, none forbidden" \
      "$ARM -Isrc -o '$W/arm/reader_test.armv5' tests/reader_test.c src/atomics_mt.c -lm &&
       qemu-arm-static -strace -D '$W/reader.strace' '$W/arm/reader_test.armv5' --no-timing > '$W/reader_st.txt' 2>&1 &&
       grep -q '^PASSED' '$W/reader_st.txt' &&
       $ARM -Isrc -o '$W/arm/nudge_test.armv5' tests/nudge_test.c src/atomics_mt.c -lm &&
       rm -rf '$W/nudge_st' &&
       mkdir -p '$W/nudge_st' &&
       qemu-arm-static -strace -D '$W/nudge.strace' '$W/arm/nudge_test.armv5' '$W/nudge_st' > '$W/nudge_st.txt' 2>&1 &&
       grep -q '^PASSED' '$W/nudge_st.txt' &&
       mkdir -p '$W/sa' &&
       cp '$W/arm/mp3dump.armv5' '$W/arm/mdj_player.armv5' '$W/arm/mdj_probe.armv5' '$W/arm/mdj_netd.armv5' '$W/arm/link_test.armv5' '$W/arm/plnet_test.armv5' '$W/sa/' &&
       python3 -I tests/syscall_audit.py --pdb '$PDB' '$W/sa/mdj_player.armv5' '$W/sa/mdj_probe.armv5' '$W/sa/mdj_netd.armv5' '$RL' '$W/sa/link_test.armv5' '$W/sa/plnet_test.armv5' $PNX --extra replace='$W/replace.strace' --extra mdjnew='$W/mdjnew.strace' --extra mdjset='$W/mdjset.strace' --extra diagA='$W/diagA.strace' --extra diagB='$W/diagB.strace' --extra diagC='$W/diagC.strace' --extra reader='$W/reader.strace' --extra nudge='$W/nudge.strace' > '$W/sa.txt' 2>&1 &&
       grep -q 'SYSCALL AUDIT PASSED' '$W/sa.txt' &&
       grep -q 'parser self-test caught 34 planted calls' '$W/sa.txt' &&
       grep -q '/replace/mdjnew/mdjset/diagA/diagB/diagC/reader/nudge under qemu-arm\$' '$W/sa.txt' &&
       {
         [ -z '$PNX' ] ||
         grep -q '/plnet_test/prolink_net/replace/mdjnew/mdjset/diagA/diagB/diagC/reader/nudge under qemu-arm\$' '$W/sa.txt';
       }"
    chk stacks.real "the threads' stacks in the real sessions stay under half" \
      "rm -rf '$W/stks' '$W/stksv' '$W/stke' '$W/stklk' &&
       cp -a '$RL/stick' '$W/stks' &&
       cp -a '$RL/stick' '$W/stksv' &&
       mkdir -p '$W/stke' '$W/stklk' &&
       qemu-arm-static '$W/arm/player_stk.armv5' --sim '$W/stk2.raw' tests/testdata/sim_link.txt --shots '$W/stklk' --stick '$W/stke' --link-serve '$W/stksv' 27216 --link-peer 27216 > '$W/stk2.log' 2>&1 &&
       grep -q 'sim: LOAD 522 .* from the LINK player: ok' '$W/stk2.log' &&
       grep '^stack:' '$W/stk2.log' > '$W/stk2.txt' &&
       grep -q 'mdj_link_server#' '$W/stk2.txt' &&
       grep -q 'app_link_job#' '$W/stk2.txt' &&
       qemu-arm-static '$W/arm/player_stk.armv5' --sim '$W/stk3.raw' tests/testdata/sim_sync.txt --shots '$W/stklk' --stick '$W/stks' > '$W/stk3.log' 2>&1 &&
       grep -q \"sim: LOAD 134 -> '\$A_TITLE' .*: ok\" '$W/stk3.log' &&
       grep -q 'key sync: ' '$W/stk3.log' &&
       grep '^stack:' '$W/stk3.log' > '$W/stk3.txt' &&
       {
         [ ! -f '$W/ta.flac' ] ||
         {
           cp '$RA.DAT' '$W/stk.DAT' &&
           cp '$RA.EXT' '$W/stk.EXT' &&
           qemu-arm-static '$W/arm/player_stk.armv5' --sim '$W/stk4.raw' tests/testdata/sim_usb.txt --track '$W/ta.flac' '$W/stk.DAT' '$W/stk.EXT' --shots '$W/stklk' > '$W/stk4.log' 2>&1 &&
           grep -q 'ta.flac: FLAC 44100 Hz' '$W/stk4.log' &&
           [ \$(grep -c 'usb: track reopened, decoding resumes' '$W/stk4.log') -ge 1 ] &&
           grep '^stack:' '$W/stk4.log' > '$W/stk4.txt';
         };
       } &&
       cat '$W/stk2.txt' '$W/stk3.txt' > '$W/stkR.txt' &&
       { [ ! -f '$W/stk4.txt' ] || cat '$W/stk4.txt' >> '$W/stkR.txt'; } &&
       awk '{for(i=1;i<NF;i++) if(\$(i+1)~/^B,?\$/&&\$i+0>131072) bad=1} END{exit bad}' '$W/stkR.txt'"
    sed 's/^/        /' "$W/stkR.txt" 2>/dev/null
  else pskip "player.real_arm to stacks.real (17 checks): ARMv5 real-track session and the syscall audit against Linux 2.6.31 (they drive the player with MDJ_REAL's tracks)"; fi
fi
chk cost.no_soft_float "no soft-float helpers in the render, draw and parse paths (the ARM926 has no FPU)" \
  "cost_no_soft_float"

section "9. CPU budget on the ARM926: exact instruction counts under qemu-arm (bench/armcount.sh, Addendum 29)"
if [ $QEMU_OK = 0 ]; then
  need "cost.build to cost.word_copies (11 checks): CPU budget (qemu-arm-static cannot run a static ARM binary here — see section 8)"
else
  chk cost.build "the bench builds for ARMv5 with symbols" \
    "$ARM -g -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/cpu_bench_sym.armv5' bench/cpu_bench.c $MAD src/atomics_mt.c -lm"
  chk cost.periods_build "the counter of audio periods builds" \
    "gcc -O2 -Wall -Werror -o '$W/periodmax' bench/periodmax.c"
  # needs: cost.build
  chk cost.deck_frame "the deck screen's frame costs at most 1.0 M ARM instructions" \
    "cost_deck_frame"
  # needs: cost.build
  chk cost.panel_copy "the frame's way to the panel costs at most 0.6 M" \
    "cost_panel_copy"
  # needs: cost.build
  chk cost.master_tempo "MASTER TEMPO costs at most 60 M a second of audio" \
    "cost_master_tempo"
  # needs: cost.build
  chk cost.master_tempo_192k "with a 192 kHz source it costs the same, within 5 %" \
    "cost_master_tempo_192k"
  # needs: cost.build cost.periods_build
  chk cost.tempo_periods "MASTER TEMPO's search is spread: no audio period takes more than 1.0 M" \
    "cost_tempo_periods"
  # needs: cost.build
  chk cost.mp3 "an MP3's decode costs at most 30 M a second of audio" \
    "cost_mp3"
  # needs: cost.build
  chk cost.flac "a FLAC's decode costs at most 15 M a second of audio" \
    "cost_flac"
  if command -v ffmpeg >/dev/null 2>&1; then
    # needs: cost.build
    chk cost.flac_192k "a FLAC of 24 bits and 192 kHz costs at most 60 M a second of audio" \
      "cost_flac_192k"
  else
    pskip "cost.flac_192k: FLAC 24/192 decode cost (Addendum 54): no ffmpeg to make the file"
  fi
  chk cost.word_copies "memcpy, memset and memmove are the word-wise ones" \
    "nm '$W/cpu_bench_sym.armv5' | grep -q ' [Tt] memcpy$' &&
     ! nm '$W/cpu_bench_sym.armv5' | grep -q 'memcpySmall'"
fi
cd "$ROOT"
section "a key step with MASTER TEMPO on (test player 5, FINDINGS Addendum 76)"
chk deck.key_step "deck_test [22]: a key step while the stretcher holds its look-ahead" \
  "sed -n '/^\[22\]/,/^\$/p' '$W/dall.txt' > '$W/d22.txt';
   [ \$(grep -c '^  ok' '$W/d22.txt') = 8 ] &&
   ! grep -q 'FAIL' '$W/d22.txt'"
if [ -n "${MDJ_REAL:-}" ] && [ -f "$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb" ]; then
  RL="$(readlink -f "$MDJ_REAL")"
  cd player
  chk beats.key_shift_3000 "master tempo on and the key shifted every 300 ms, sync_trim_us 3000" \
    "printf 'sync_trim_us=3000\n' > '$W/trimKO.txt' &&
     rm -rf '$W/stickKO' &&
     cp -a '$RL/stick' '$W/stickKO' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 MDJ_SIM_PERIOD=96 '$W/mdj_player' --sim '$W/simKO.raw' tests/testdata/sim_ksmton.txt --shots '$W' --stick '$W/stickKO' --settings '$W/trimKO.txt' > '$W/trimKO.out' 2>&1 &&
     python3 -I tests/stall_check.py --trim '$W/trimKO.out' tests/testdata/sim_ksmton.txt --seams 0"
  chk beats.key_shift_20000 "the same at sync_trim_us 20000" \
    "printf 'sync_trim_us=20000\n' > '$W/trimKO2.txt' &&
     rm -rf '$W/stickKO2' &&
     cp -a '$RL/stick' '$W/stickKO2' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 MDJ_SIM_PERIOD=96 '$W/mdj_player' --sim '$W/simKO2.raw' tests/testdata/sim_ksmton.txt --shots '$W' --stick '$W/stickKO2' --settings '$W/trimKO2.txt' > '$W/trimKO2.out' 2>&1 &&
     python3 -I tests/stall_check.py --trim '$W/trimKO2.out' tests/testdata/sim_ksmton.txt --seams 0 &&
     MDJ_SIM_TRACE=1 MDJ_SIM_BLOCKS=1 '$W/mdj_player' --sim '$W/simKO3.raw' tests/testdata/sim_ksmton.txt --shots '$W' --stick '$W/stickKO2' --settings '$W/trimKO2.txt' > '$W/trimKO3.out' 2>&1 &&
     python3 -I tests/stall_check.py --trim '$W/trimKO3.out' tests/testdata/sim_ksmton.txt --seams 0"
  cd "$ROOT"
else pskip "beats.key_shift_3000, beats.key_shift_20000: the key-step session with master tempo on (test player 5, FINDINGS Addendum 76 §19): MDJ_REAL with its stick/ layout"; fi

section "the clock's runs, the frame heard (test player 5.1, FINDINGS Addendum 77)"
cd player
chk span.host "span_test, host and ASan+UBSan: the clock's runs give what the per-frame loop gave" \
  "gcc -O2 -std=gnu11 -Wall -Werror -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/span_test' tests/span_test.c -lm &&
   '$W/span_test' > '$W/span.txt' &&
   grep -q '^ALL SPAN TESTS PASSED (0 failures)\$' '$W/span.txt' &&
   [ \$(grep -c '^  ok' '$W/span.txt') = 20 ] &&
   ! grep -q 'FAIL' '$W/span.txt' &&
   gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/span_san' tests/span_test.c -lm &&
   ASAN_OPTIONS=detect_leaks=0 '$W/span_san' > '$W/span_san.txt' 2> '$W/span_san.err' &&
   cmp -s '$W/span.txt' '$W/span_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer' '$W/span_san.err'"
chk span.x32 "span_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/span32' tests/span_test.c &&
   '$W/span32' > '$W/span32.txt' &&
   cmp -s '$W/span.txt' '$W/span32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk span.arm "span_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/span_test.armv5' tests/span_test.c src/atomics_mt.c -lm &&
     file '$W/arm/span_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/span_test.armv5' > '$W/span_arm.txt' &&
     cmp -s '$W/span.txt' '$W/span_arm.txt'"
else need "span.arm: ARMv5 span_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"
chk deck.shown_frame "deck_test [23]: the screen and the jog display at the frame heard" \
  "sed -n '/^\[23\]/,/^\$/p' '$W/dall.txt' > '$W/d23.txt';
   [ \$(grep -c '^  ok' '$W/d23.txt') = 16 ] &&
   ! grep -q 'FAIL' '$W/d23.txt'"
chk source.shown_frame "the screen and the jog display take the frame heard" \
  "words 14"
if [ $QEMU_OK = 1 ]; then
  # needs: cost.build cost.periods_build
  chk cost.tempo_window "MASTER TEMPO through the decoded window: at most 45 M a second, no period above 0.5 M" \
    "cost_tempo_window"
else need "cost.tempo_window: the keylock's cost through the decoded window (test player 5.1): qemu-arm and §9's cpu_bench_sym.armv5 and periodmax"; fi

section "the 1 ms reader, the jog recorder (test player 6a, FINDINGS Addendum 78)"
cd player
chk reader.host "reader_test, host and ASan+UBSan: the 1 ms reader keeps the keys' order" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/reader_test' tests/reader_test.c -lm -lpthread &&
   '$W/reader_test' > '$W/reader.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/reader.txt' &&
   [ \$(grep -c '^  ok ' '$W/reader.txt') = 55 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/reader_san' tests/reader_test.c -lm -lpthread &&
   '$W/reader_san' > '$W/reader_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/reader_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/reader_san.txt') = 55 ]"
chk reader.tsan "the reader's thread against the main side, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fsanitize=thread -Isrc -o '$W/reader_tsan' tests/reader_test.c -lm -lpthread &&
   {
     SA='';
     setarch \$(uname -m) -R true 2>/dev/null &&
     SA=\"setarch \$(uname -m) -R\";
     \$SA '$W/reader_tsan' > '$W/reader_tsan.txt' 2>&1;
   } &&
   grep -qx 'PASSED: 0 failure(s)' '$W/reader_tsan.txt' &&
   ! grep -q ThreadSanitizer '$W/reader_tsan.txt'"
chk reader.x32 "reader_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/reader32' tests/reader_test.c -lm &&
   '$W/reader32' > '$W/reader32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/reader32.txt' &&
   [ \$(grep -c '^  ok ' '$W/reader32.txt') = 55 ]"
if [ $QEMU_OK = 1 ]; then
  chk reader.arm "reader_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/reader_test.armv5' tests/reader_test.c src/atomics_mt.c -lm &&
     file '$W/arm/reader_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/reader_test.armv5' --no-timing > '$W/reader_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/reader_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/reader_arm.txt') = 50 ]"
else need "reader.arm: ARMv5 reader_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk jogrec.host "jogrec_test, host and ASan+UBSan: the jog recorder's file" \
  "rm -rf '$W/jr1' '$W/jr2' &&
   mkdir -p '$W/jr1' '$W/jr2' &&
   gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/jogrec_test' tests/jogrec_test.c -lpthread &&
   '$W/jogrec_test' '$W/jr1' > '$W/jogrec.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jogrec.txt' &&
   [ \$(grep -c '^  ok ' '$W/jogrec.txt') = 13 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/jogrec_san' tests/jogrec_test.c -lpthread &&
   '$W/jogrec_san' '$W/jr2' > '$W/jogrec_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jogrec_san.txt' &&
   cmp '$W/jr1/rt.bin' '$W/jr2/rt.bin' &&
   cmp '$W/jr1/full.bin' '$W/jr2/full.bin'"
chk jogrec.x32 "jogrec_test as a 32-bit binary" \
  "rm -rf '$W/jr3' &&
   mkdir -p '$W/jr3' &&
   $X32 -Isrc -o '$W/jogrec32' tests/jogrec_test.c &&
   '$W/jogrec32' '$W/jr3' > '$W/jogrec32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jogrec32.txt' &&
   cmp '$W/jr1/rt.bin' '$W/jr3/rt.bin' &&
   cmp '$W/jr1/full.bin' '$W/jr3/full.bin'"
if [ $QEMU_OK = 1 ]; then
  chk jogrec.arm "jogrec_test as compiled for the unit" \
    "rm -rf '$W/jr4' &&
     mkdir -p '$W/jr4' &&
     $ARM -Isrc -o '$W/arm/jogrec_test.armv5' tests/jogrec_test.c src/atomics_mt.c &&
     file '$W/arm/jogrec_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/jogrec_test.armv5' '$W/jr4' > '$W/jogrec_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/jogrec_arm.txt' &&
     cmp '$W/jr1/rt.bin' '$W/jr4/rt.bin' &&
     cmp '$W/jr1/full.bin' '$W/jr4/full.bin'"
else need "jogrec.arm: ARMv5 jogrec_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk jogrec.sim "the jog recorder through the player" \
  "rm -rf '$W/jrs1' '$W/jrs2' '$W/jrs3' &&
   mkdir -p '$W/jrs1' '$W/jrs2' '$W/jrs3' &&
   '$W/mdj_player' --sim '$W/jrs1/a.raw' tests/testdata/sim_jogrec.txt --shots '$W/jrs1' --unit 0x0d $T3 > '$W/jrs1/log' 2>&1 &&
   python3 -I tests/jogrec_check.py '$W/jrs1/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
   python3 -I ../tools/mdj_jogrec.py '$W/jrs1/mdj_jogrec.bin' | kept | grep -q '12 records (9 reads, 3 of the deck.s state)' &&
   grep -q 'jogrec: the flag is gone: 12 records (9 reads, 3 of the deck.s state) written to' '$W/jrs1/log' &&
   '$W/player_san' --sim '$W/jrs2/a.raw' tests/testdata/sim_jogrec.txt --shots '$W/jrs2' --unit 0x0d $T3 > '$W/jrs2/log' 2>&1 &&
   cmp '$W/jrs1/mdj_jogrec.bin' '$W/jrs2/mdj_jogrec.bin' &&
   '$W/player32' --sim '$W/jrs3/a.raw' tests/testdata/sim_jogrec.txt --shots '$W/jrs3' --unit 0x0d $T3 > '$W/jrs3/log' 2>&1 &&
   cmp '$W/jrs1/mdj_jogrec.bin' '$W/jrs3/mdj_jogrec.bin'"
if [ $QEMU_OK = 1 ]; then
  chk jogrec.sim_arm "the jog recorder through the image's player" \
    "rm -rf '$W/jrs4' &&
     mkdir -p '$W/jrs4' &&
     qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/jrs4/a.raw' tests/testdata/sim_jogrec.txt --shots '$W/jrs4' --unit 0x0d $T3 > '$W/jrs4/log' 2>&1 &&
     python3 -I tests/jogrec_check.py '$W/jrs4/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
     cmp '$W/jrs1/mdj_jogrec.bin' '$W/jrs4/mdj_jogrec.bin'"
else need "jogrec.sim_arm: the jog recorder through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk order.sim "the keys' and the jog's order through the 1 ms reader" \
  "printf 'quantize=0\n' > '$W/ordq1.txt' &&
   cp '$W/ordq1.txt' '$W/ordq2.txt' &&
   cp '$W/ordq1.txt' '$W/ordq3.txt' &&
   MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 '$W/mdj_player' --sim '$W/ord1.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq1.txt' $T3 > '$W/ord1.log' 2>&1 &&
   MDJ_SIM_DRAIN=block MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 '$W/mdj_player' --sim '$W/ord2.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq2.txt' $T3 > '$W/ord2.log' 2>&1 &&
   cmp -n 687960 '$W/ord1.raw' '$W/ord2.raw' &&
   grep -q 'sim: reader: HOT1 down at once' '$W/ord1.log' &&
   grep -q 'sim: reader: AUTO_LOOP_4 down at once' '$W/ord1.log' &&
   grep -q 'sim: reader: HOT1 down to the main loop' '$W/ord2.log' &&
   grep -q 'sim: reader: AUTO_LOOP_4 down to the main loop' '$W/ord2.log' &&
   [ \"\$(grep 'touched 1' '$W/ord2.log' | head -1 | grep -o 'VINYL [01]')\" = 'VINYL 0' ] &&
   grep -q '^sim: ev 1800 LADDER 0 1835 -> pos 41365 ' '$W/ord1.log' &&
   grep -q '^sim: ev 1800 LADDER 0 1835 -> pos 41365 ' '$W/ord2.log' &&
   MDJ_SIM_DRAIN=block MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 '$W/player_san' --sim '$W/ord3.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq3.txt' $T3 > '$W/ord3.log' 2>&1 &&
   cmp '$W/ord2.raw' '$W/ord3.raw' &&
   grep -q 'sim: reader: HOT1 down to the main loop' '$W/ord3.log' &&
   grep -q 'sim: reader: AUTO_LOOP_4 down to the main loop' '$W/ord3.log' &&
   [ \"\$(grep 'touched 1' '$W/ord3.log' | head -1 | grep -o 'VINYL [01]')\" = 'VINYL 0' ]"
chk source.one_reader "/dev/keyb has one reader and one writer of its LED records" \
  "words 22"
chk source.deck_writes_locked "the main loop writes the deck's settings under its lock" \
  "words 3"
chk source.deck_past_lock "nobody uses the deck by another name once its lock was let go, but two with reasons" \
  "words 1"
chk source.reader_rules "what the reader prints stands behind the simulator's question, and no code is built for the unit's processor alone" \
  "words 3"
chk order.sim_x32 "the keys' and the jog's order as a 32-bit binary" \
  "printf 'quantize=0\n' > '$W/ordq4.txt' &&
   MDJ_SIM_DRAIN=block MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 '$W/player32' --sim '$W/ord4.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq4.txt' $T3 > '$W/ord4.log' 2>&1 &&
   cmp -n 687960 '$W/ord1.raw' '$W/ord4.raw' &&
   cmp '$W/ord2.raw' '$W/ord4.raw' &&
   grep -q 'sim: reader: HOT1 down to the main loop' '$W/ord4.log' &&
   grep -q 'sim: reader: AUTO_LOOP_4 down to the main loop' '$W/ord4.log' &&
   [ \"\$(grep 'touched 1' '$W/ord4.log' | head -1 | grep -o 'VINYL [01]')\" = 'VINYL 0' ] &&
   grep -q '^sim: ev 1800 LADDER 0 1835 -> pos 41365 ' '$W/ord4.log'"
if [ $QEMU_OK = 1 ]; then
  chk order.sim_arm "the keys' and the jog's order through the image's player" \
    "printf 'quantize=0\n' > '$W/ordq5.txt' &&
     cp '$W/ordq5.txt' '$W/ordq6.txt' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ord6.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq6.txt' $T3 > '$W/ord6.log' 2>&1 &&
     MDJ_SIM_DRAIN=block MDJ_SIM_TRACE=1 MDJ_SIM_RDTRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ord5.raw' tests/testdata/sim_order.txt --shots '$W' --unit 0x0d --settings '$W/ordq5.txt' $T3 > '$W/ord5.log' 2>&1 &&
     cmp -n 687960 '$W/ord6.raw' '$W/ord5.raw' &&
     grep -q 'sim: reader: HOT1 down at once' '$W/ord6.log' &&
     grep -q 'sim: reader: AUTO_LOOP_4 down at once' '$W/ord6.log' &&
     grep -q 'sim: reader: HOT1 down to the main loop' '$W/ord5.log' &&
     grep -q 'sim: reader: AUTO_LOOP_4 down to the main loop' '$W/ord5.log' &&
     [ \"\$(grep 'touched 1' '$W/ord5.log' | head -1 | grep -o 'VINYL [01]')\" = 'VINYL 0' ] &&
     grep -q '^sim: ev 1800 LADDER 0 1835 -> pos 41365 ' '$W/ord6.log' &&
     grep -q '^sim: ev 1800 LADDER 0 1835 -> pos 41365 ' '$W/ord5.log'"
else need "order.sim_arm: the keys' and the jog's order through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"

section "the far jump (test player 6a, FINDINGS Addendum 78)"
cd player
chk farjump.host "farjump_test, host and ASan+UBSan: a far jump lands with its pre-roll" \
  "rm -rf '$W/fj1' '$W/fj2' '$W/fjmad' &&
   mkdir -p '$W/fj1' '$W/fj2' '$W/fjmad' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/farjump_test' tests/farjump_test.c $MAD -lm &&
   '$W/farjump_test' '$W/fj1' > '$W/fj.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/fj.txt' &&
   [ \$(grep -c '^  ok' '$W/fj.txt') = 64 ] &&
   ! grep -q 'FAIL' '$W/fj.txt' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/fjmad/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/farjump_san' tests/farjump_test.c '$W'/fjmad/*.o -lm &&
   ASAN_OPTIONS=detect_leaks=1 '$W/farjump_san' '$W/fj2' > '$W/fj_san.txt' 2> '$W/fj_san.err' &&
   cmp -s '$W/fj.txt' '$W/fj_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/fj_san.err'"
chk farjump.x32 "farjump_test as a 32-bit binary" \
  "rm -rf '$W/fj3' &&
   mkdir -p '$W/fj3' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/farjump32' tests/farjump_test.c $MAD &&
   '$W/farjump32' '$W/fj3' > '$W/fj32.txt' &&
   cmp -s '$W/fj.txt' '$W/fj32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk farjump.arm "farjump_test as compiled for the unit" \
    "rm -rf '$W/fj4' &&
     mkdir -p '$W/fj4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/farjump_test.armv5' tests/farjump_test.c $MAD src/atomics_mt.c &&
     file '$W/arm/farjump_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/farjump_test.armv5' '$W/fj4' > '$W/fj_arm.txt' &&
     cmp -s '$W/fj.txt' '$W/fj_arm.txt'"
else need "farjump.arm: ARMv5 farjump_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"

section "the reader beside the main loop (test player 6a, FINDINGS Addendum 78)"
cd player
chk rdmain.host "rdmain_test, host and ASan+UBSan: the player's own reader thread beside its main loop" \
  "gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/rdmain' tests/rdmain_test.c $MAD -lpthread -lm &&
   '$W/rdmain' tests/testdata '$W' > '$W/rdmain.txt' 2> '$W/rdmain.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rdmain.txt' &&
   [ \$(grep -c '^  ok ' '$W/rdmain.txt') = 29 ] &&
   mkdir -p '$W/rdmo' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/rdmo/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/rdmain_san' tests/rdmain_test.c '$W/rdmo/'*.o -lpthread -lm &&
   '$W/rdmain_san' tests/testdata '$W' > '$W/rdmain_san.txt' 2> '$W/rdmain_san.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rdmain_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/rdmain_san.txt') = 29 ]"
chk rdmain.tsan "rdmain_test, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=thread -o '$W/rdmain_tsan' tests/rdmain_test.c $MAD -lpthread -lm &&
   {
     SA='';
     setarch \$(uname -m) -R true 2>/dev/null &&
     SA=\"setarch \$(uname -m) -R\";
     \$SA '$W/rdmain_tsan' tests/testdata '$W' > '$W/rdmain_tsan.txt' 2> '$W/rdmain_tsan.err';
   } &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rdmain_tsan.txt' &&
   [ \$(grep -c '^  ok ' '$W/rdmain_tsan.txt') = 29 ] &&
   ! grep -q ThreadSanitizer '$W/rdmain_tsan.err' '$W/rdmain_tsan.txt'"
chk rdmain.x32 "rdmain_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/rdmain32' tests/rdmain_test.c $MAD -lpthread -lm &&
   '$W/rdmain32' tests/testdata '$W' > '$W/rdmain32.txt' 2> '$W/rdmain32.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rdmain32.txt' &&
   [ \$(grep -c '^  ok ' '$W/rdmain32.txt') = 29 ]"
if [ $QEMU_OK = 1 ]; then
  chk rdmain.arm "rdmain_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/rdmain.armv5' tests/rdmain_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     file '$W/arm/rdmain.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/rdmain.armv5' tests/testdata '$W' > '$W/rdmain_arm.txt' 2> '$W/rdmain_arm.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/rdmain_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/rdmain_arm.txt') = 29 ]"
else need "rdmain.arm: ARMv5 rdmain_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk source.reader_start "the 1 ms reader starts behind the diagnostics, and the main loop's passes behind that" \
  "words 3"
chk source.priorities "the 1 ms reader runs below the audio thread" \
  "words 15"
chk source.unlocked_closed "three accesses to the deck stay under its lock" \
  "words 13"
cd "$ROOT"

section "the CDJ's nudge (test player 6b, FINDINGS Addendum 79)"
cd player
chk nudge.host "nudge_test, host and ASan+UBSan: the CDJ's measured nudge" \
  "rm -rf '$W/nd1' '$W/nd2' &&
   mkdir -p '$W/nd1' '$W/nd2' &&
   gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/nudge_test' tests/nudge_test.c -lm &&
   '$W/nudge_test' '$W/nd1' > '$W/nudge.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/nudge.txt' &&
   [ \$(grep -c '^  ok ' '$W/nudge.txt') = 33 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/nudge_san' tests/nudge_test.c -lm &&
   '$W/nudge_san' '$W/nd2' > '$W/nudge_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/nudge_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/nudge_san.txt') = 33 ]"
chk nudge.x32 "nudge_test as a 32-bit binary" \
  "rm -rf '$W/nd3' &&
   mkdir -p '$W/nd3' &&
   $X32 -Isrc -o '$W/nudge32' tests/nudge_test.c -lm &&
   '$W/nudge32' '$W/nd3' > '$W/nudge32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/nudge32.txt' &&
   [ \$(grep -c '^  ok ' '$W/nudge32.txt') = 33 ]"
if [ $QEMU_OK = 1 ]; then
  chk nudge.arm "nudge_test as compiled for the unit" \
    "rm -rf '$W/nd4' &&
     mkdir -p '$W/nd4' &&
     $ARM -Isrc -o '$W/arm/nudge_test.armv5' tests/nudge_test.c src/atomics_mt.c -lm &&
     file '$W/arm/nudge_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/nudge_test.armv5' '$W/nd4' > '$W/nudge_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/nudge_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/nudge_arm.txt') = 33 ]"
else need "nudge.arm: ARMv5 nudge_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk nudge.sim "the nudge through the player" \
  "rm -rf '$W/nds1' '$W/nds2' '$W/nds3' &&
   mkdir -p '$W/nds1' '$W/nds2' '$W/nds3' &&
   MDJ_SIM_PERIOD=256 '$W/mdj_player' --sim '$W/nds1/a.raw' tests/testdata/sim_nudge.txt --shots '$W/nds1' --unit 0x0d $T3 > '$W/nds1/log' 2>&1 &&
   python3 -I tests/nudge_check.py '$W/nds1/log' '$W/nds1/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
   MDJ_SIM_PERIOD=256 '$W/player_san' --sim '$W/nds2/a.raw' tests/testdata/sim_nudge.txt --shots '$W/nds2' --unit 0x0d $T3 > '$W/nds2/log' 2>&1 &&
   python3 -I tests/nudge_check.py '$W/nds2/log' '$W/nds2/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
   cmp '$W/nds1/mdj_jogrec.bin' '$W/nds2/mdj_jogrec.bin' &&
   MDJ_SIM_PERIOD=256 '$W/player32' --sim '$W/nds3/a.raw' tests/testdata/sim_nudge.txt --shots '$W/nds3' --unit 0x0d $T3 > '$W/nds3/log' 2>&1 &&
   python3 -I tests/nudge_check.py '$W/nds3/log' '$W/nds3/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
   cmp '$W/nds1/mdj_jogrec.bin' '$W/nds3/mdj_jogrec.bin' &&
   [ \"\$(grep '^sim: push' '$W/nds1/log')\" = \"\$(grep '^sim: push' '$W/nds2/log')\" ] &&
   [ \"\$(grep '^sim: push' '$W/nds1/log')\" = \"\$(grep '^sim: push' '$W/nds3/log')\" ]"
if [ $QEMU_OK = 1 ]; then
  chk nudge.sim_arm "the nudge through the image's player" \
    "rm -rf '$W/nds4' &&
     mkdir -p '$W/nds4' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/nds4/a.raw' tests/testdata/sim_nudge.txt --shots '$W/nds4' --unit 0x0d $T3 > '$W/nds4/log' 2>&1 &&
     python3 -I tests/nudge_check.py '$W/nds4/log' '$W/nds4/mdj_jogrec.bin' | kept | grep -q '^PASSED' &&
     cmp '$W/nds1/mdj_jogrec.bin' '$W/nds4/mdj_jogrec.bin' &&
     [ \"\$(grep '^sim: push' '$W/nds1/log')\" = \"\$(grep '^sim: push' '$W/nds4/log')\" ]"
else need "nudge.sim_arm: the nudge through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"

section "the digital output, a platter let go, START and STOP TIME (test player 6c, FINDINGS Addendum 80)"
cd player
chk mirror.host "mirror_test, host and ASan+UBSan: the digital output follows the analogue one" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/mirror_test' tests/mirror_test.c -lm &&
   '$W/mirror_test' > '$W/mirror.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/mirror.txt' &&
   [ \$(grep -c '^  ok ' '$W/mirror.txt') = 19 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/mirror_san' tests/mirror_test.c -lm &&
   '$W/mirror_san' > '$W/mirror_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/mirror_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/mirror_san.txt') = 19 ]"
chk mirror.x32 "mirror_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/mirror32' tests/mirror_test.c -lm &&
   '$W/mirror32' > '$W/mirror32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/mirror32.txt' &&
   [ \$(grep -c '^  ok ' '$W/mirror32.txt') = 19 ]"
if [ $QEMU_OK = 1 ]; then
  chk mirror.arm "mirror_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/mirror_test.armv5' tests/mirror_test.c src/atomics_mt.c -lm &&
     file '$W/arm/mirror_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/mirror_test.armv5' > '$W/mirror_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/mirror_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/mirror_arm.txt') = 19 ]"
else need "mirror.arm: ARMv5 mirror_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk backspin.host "backspin_test, host and ASan+UBSan: the CDJ's VINYL rule for a platter let go" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/backspin_test' tests/backspin_test.c -lm -lpthread &&
   '$W/backspin_test' > '$W/backspin.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/backspin.txt' &&
   [ \$(grep -c '^  ok ' '$W/backspin.txt') = 35 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/backspin_san' tests/backspin_test.c -lm -lpthread &&
   '$W/backspin_san' > '$W/backspin_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/backspin_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/backspin_san.txt') = 35 ]"
chk backspin.x32 "backspin_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/backspin32' tests/backspin_test.c -lm &&
   '$W/backspin32' > '$W/backspin32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/backspin32.txt' &&
   [ \$(grep -c '^  ok ' '$W/backspin32.txt') = 35 ]"
if [ $QEMU_OK = 1 ]; then
  chk backspin.arm "backspin_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/backspin_test.armv5' tests/backspin_test.c src/atomics_mt.c -lm &&
     file '$W/arm/backspin_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/backspin_test.armv5' > '$W/backspin_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/backspin_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/backspin_arm.txt') = 35 ]"
else need "backspin.arm: ARMv5 backspin_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk knob.host "knob_test, host and ASan+UBSan: the START and STOP TIME knobs" \
  "gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/knob_test' tests/knob_test.c -lm &&
   '$W/knob_test' > '$W/knob.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/knob.txt' &&
   [ \$(grep -c '^  ok ' '$W/knob.txt') = 5 ] &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/knob_san' tests/knob_test.c -lm &&
   '$W/knob_san' > '$W/knob_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/knob_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/knob_san.txt') = 5 ]"
chk knob.x32 "knob_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/knob32' tests/knob_test.c -lm &&
   '$W/knob32' > '$W/knob32.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/knob32.txt' &&
   [ \$(grep -c '^  ok ' '$W/knob32.txt') = 5 ]"
if [ $QEMU_OK = 1 ]; then
  chk knob.arm "knob_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/knob_test4.armv5' tests/knob_test.c src/atomics_mt.c -lm &&
     file '$W/arm/knob_test4.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/knob_test4.armv5' > '$W/knob_arm.txt' 2>&1 &&
     grep -qx 'PASSED: 0 failure(s)' '$W/knob_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/knob_arm.txt') = 5 ]"
else need "knob.arm: ARMv5 knob_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk backspin.sim "the CDJ's VINYL rule through the player, against the CDJ's model" \
  "rm -rf '$W/bs1' '$W/bs2' '$W/bs3' &&
   python3 -I tests/backspin_check.py --make '$W/bs1' &&
   python3 -I tests/backspin_check.py --wav '$W/bs1/x10.wav' &&
   cp -r '$W/bs1' '$W/bs2' &&
   cp -r '$W/bs1' '$W/bs3' &&
   for f in '$W'/bs1/*_*.txt; do
     n=\$(basename \$f .txt);
     TR=\"$T3\";
     case \$n in *10_*) TR=\"--track $W/bs1/x10.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT\";;
     esac;
     MDJ_SIM_PERIOD=256 '$W/mdj_player' --sim /dev/null \$f --shots '$W/bs1' --unit 0x0d \$TR > '$W/bs1/'\$n.log 2>&1 ||
     exit 1;
     MDJ_SIM_PERIOD=256 '$W/player_san' --sim /dev/null \$f --shots '$W/bs2' --unit 0x0d \$TR > '$W/bs2/'\$n.log 2>&1 ||
     exit 1;
     MDJ_SIM_PERIOD=256 '$W/player32' --sim /dev/null \$f --shots '$W/bs3' --unit 0x0d \$TR > '$W/bs3/'\$n.log 2>&1 ||
     exit 1;
     [ \"\$(grep '^sim: bs' '$W/bs1/'\$n.log)\" = \"\$(grep '^sim: bs' '$W/bs2/'\$n.log)\" ] &&
     [ \"\$(grep '^sim: bs' '$W/bs1/'\$n.log)\" = \"\$(grep '^sim: bs' '$W/bs3/'\$n.log)\" ] ||
     exit 1;
   done &&
   python3 -I tests/backspin_check.py --check '$W/bs1' | kept | grep -q '^PASSED: 33 sessions' &&
   python3 -I tests/backspin_check.py --check '$W/bs2' | kept | grep -q '^PASSED: 33 sessions' &&
   python3 -I tests/backspin_check.py --check '$W/bs3' | kept | grep -q '^PASSED: 33 sessions'"
if [ $QEMU_OK = 1 ]; then
  chk backspin.sim_arm "the CDJ's VINYL rule through the image's player" \
    "rm -rf '$W/bs4' &&
     cp -r '$W/bs1' '$W/bs4' &&
     rm -f '$W'/bs4/*.log &&
     for f in '$W'/bs4/*_*.txt; do
       n=\$(basename \$f .txt);
       TR=\"$T3\";
       case \$n in *10_*) TR=\"--track $W/bs4/x10.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT\";;
       esac;
       MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null \$f --shots '$W/bs4' --unit 0x0d \$TR > '$W/bs4/'\$n.log 2>&1 ||
       exit 1;
       [ \"\$(grep '^sim: bs' '$W/bs1/'\$n.log)\" = \"\$(grep '^sim: bs' '$W/bs4/'\$n.log)\" ] ||
       exit 1;
     done &&
     python3 -I tests/backspin_check.py --check '$W/bs4' | kept | grep -q '^PASSED: 33 sessions'"
else need "backspin.sim_arm: the CDJ's VINYL rule through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk knob.sim "the START and STOP TIME knobs through the player" \
  "rm -rf '$W/kq1' '$W/kq2' '$W/kq3' &&
   python3 -I tests/backspin_check.py --make '$W/kq1' &&
   python3 -I tests/knob_check.py --wav48 '$W/kq1/k48.wav' &&
   cp -r '$W/kq1' '$W/kq2' &&
   cp -r '$W/kq1' '$W/kq3' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_knob.txt --shots '$W/kq'\$k --unit 0x0d $T3 > '$W/kq'\$k/log 2>&1 &&
     python3 -I tests/knob_check.py '$W/kq'\$k/log | kept | grep -q '^PASSED' &&
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_knob.txt --shots '$W/kq'\$k --unit 0x0d --track '$W/kq'\$k/k48.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/kq'\$k/log48 2>&1 &&
     grep -q '^loaded .*k48.wav: WAV 48000 Hz' '$W/kq'\$k/log48 &&
     python3 -I tests/knob_check.py '$W/kq'\$k/log48 | kept | grep -q '^PASSED' &&
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_knobunit.txt --shots '$W/kq'\$k --unit 0x0d $T3 > '$W/kq'\$k/u0d 2>&1 &&
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_knobunit.txt --shots '$W/kq'\$k --unit 0x15 $T3 > '$W/kq'\$k/u15 2>&1 &&
     python3 -I tests/knob_check.py --unit '$W/kq'\$k/u0d '$W/kq'\$k/u15 | kept | grep -q '^PASSED' ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk knob.sim_arm "the START and STOP TIME knobs through the image's player" \
    "rm -rf '$W/kq4' &&
     python3 -I tests/backspin_check.py --make '$W/kq4' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_knob.txt --shots '$W/kq4' --unit 0x0d $T3 > '$W/kq4/log' 2>&1 &&
     python3 -I tests/knob_check.py '$W/kq4/log' | kept | grep -q '^PASSED' &&
     python3 -I tests/knob_check.py --wav48 '$W/kq4/k48.wav' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_knob.txt --shots '$W/kq4' --unit 0x0d --track '$W/kq4/k48.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/kq4/log48' 2>&1 &&
     grep -q '^loaded .*k48.wav: WAV 48000 Hz' '$W/kq4/log48' &&
     python3 -I tests/knob_check.py '$W/kq4/log48' | kept | grep -q '^PASSED' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_knobunit.txt --shots '$W/kq4' --unit 0x0d $T3 > '$W/kq4/u0d' 2>&1 &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_knobunit.txt --shots '$W/kq4' --unit 0x15 $T3 > '$W/kq4/u15' 2>&1 &&
     python3 -I tests/knob_check.py --unit '$W/kq4/u0d' '$W/kq4/u15' | kept | grep -q '^PASSED'"
else need "knob.sim_arm: the START and STOP TIME knobs through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk stepup.sim "the self-tuning's line says whether the new buffer is kept" \
  "for p in mdj_player player_san player32; do
     rm -rf '$W/su' &&
     mkdir -p '$W/su' &&
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_stepup.txt --settings '$W/su/s.txt' $T3 > '$W/su/a' 2>&1 &&
     grep -qx 'audio: xrun while live: stepping the buffer up to 256 x 5 (29.0 ms), to be saved in the settings' '$W/su/a' &&
     grep -qx 'audio: xrun while live at 256 x 5 (within 10 s of the last step)' '$W/su/a' &&
     grep -qx 'audio_periods=5' '$W/su/s.txt' &&
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_stepup.txt $T3 > '$W/su/b' 2>&1 &&
     grep -qx 'audio: xrun while live: stepping the buffer up to 256 x 5 (29.0 ms), kept for this run only' '$W/su/b' &&
     ! grep -q 'to be saved' '$W/su/b' &&
     [ \"\$(ls '$W/su')\" = \"\$(printf 'a\nb\ns.txt')\" ] ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk stepup.sim_arm "the same line from the image's player" \
    "rm -rf '$W/su4' &&
     mkdir -p '$W/su4' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_stepup.txt --settings '$W/su4/s.txt' $T3 > '$W/su4/a' 2>&1 &&
     grep -qx 'audio: xrun while live: stepping the buffer up to 256 x 5 (29.0 ms), to be saved in the settings' '$W/su4/a' &&
     grep -qx 'audio_periods=5' '$W/su4/s.txt' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_stepup.txt $T3 > '$W/su4/b' 2>&1 &&
     grep -qx 'audio: xrun while live: stepping the buffer up to 256 x 5 (29.0 ms), kept for this run only' '$W/su4/b'"
else need "stepup.sim_arm: the step-up line from the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk nudge.no_switch "the nudge's level switch is gone" \
  "! grep -rq 'mdj_nudge_level' src/ &&
   ! grep -aq 'mdj_nudge_level' '$W/arm/mdj_player.armv5' &&
   grep -aq 'mdj_jogrec' '$W/arm/mdj_player.armv5'"
section "VINYL switched off during a coast (test player 6c, FINDINGS Addendum 80)"
chk vinyloff.sim "VINYL switched off during a backspin's coast" \
  "rm -rf '$W/cv1' '$W/cv2' '$W/cv3' &&
   python3 -I tests/backspin_check.py --make '$W/cv1' &&
   python3 -I tests/knob_check.py --wav48 '$W/cv1/k48.wav' &&
   python3 -I tests/coast_check.py --mysetting '$W/cv1/msc' &&
   cp -r '$W/cv1' '$W/cv2' &&
   cp -r '$W/cv1' '$W/cv3' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_vinyloff.txt --shots '$W/cv'\$k --unit 0x0d --stick '$W/cv'\$k/msc --track '$W/cv'\$k/k48.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/cv'\$k/vinyl 2>&1 &&
     python3 -I tests/coast_check.py --vinyl '$W/cv'\$k/vinyl | kept | grep -q '^PASSED' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=256 '$W/'\$p --sim /dev/null tests/testdata/sim_coastbeat.txt --shots '$W/cv'\$k --unit 0x0d $T3 > '$W/cv'\$k/beats 2>&1 &&
     python3 -I tests/coast_check.py --beats '$W/cv'\$k/beats | kept | grep -q '^PASSED' ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk vinyloff.sim_arm "the same through the image's player, and no beat while the platter drives the track" \
    "rm -rf '$W/cv4' &&
     python3 -I tests/backspin_check.py --make '$W/cv4' &&
     python3 -I tests/knob_check.py --wav48 '$W/cv4/k48.wav' &&
     python3 -I tests/coast_check.py --mysetting '$W/cv4/msc' &&
     MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_vinyloff.txt --shots '$W/cv4' --unit 0x0d --stick '$W/cv4/msc' --track '$W/cv4/k48.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/cv4/vinyl' 2>&1 &&
     python3 -I tests/coast_check.py --vinyl '$W/cv4/vinyl' | kept | grep -q '^PASSED' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=256 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_coastbeat.txt --shots '$W/cv4' --unit 0x0d $T3 > '$W/cv4/beats' 2>&1 &&
     python3 -I tests/coast_check.py --beats '$W/cv4/beats' | kept | grep -q '^PASSED'"
else need "vinyloff.sim_arm: VINYL switched off during a coast through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
section "what the decoder fills first after a jump (test player 6d, FINDINGS Addendum 81)"
chk fillorder.host "fillorder_test, host and ASan+UBSan: what the decoder fills first after a jump" \
  "rm -rf '$W/fo1' '$W/fo2' '$W/fomad' &&
   mkdir -p '$W/fo1' '$W/fo2' '$W/fomad' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/fillorder_test' tests/fillorder_test.c $MAD -lm -lpthread &&
   '$W/fillorder_test' '$W/fo1' > '$W/fo.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/fo.txt' &&
   [ \$(grep -c '^  ok' '$W/fo.txt') = 36 ] &&
   ! grep -q 'FAIL' '$W/fo.txt' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/fomad/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/fillorder_san' tests/fillorder_test.c '$W'/fomad/*.o -lm -lpthread &&
   ASAN_OPTIONS=detect_leaks=1 '$W/fillorder_san' '$W/fo2' > '$W/fo_san.txt' 2> '$W/fo_san.err' &&
   cmp -s '$W/fo.txt' '$W/fo_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/fo_san.err'"
chk fillorder.x32 "fillorder_test as a 32-bit binary" \
  "rm -rf '$W/fo3' &&
   mkdir -p '$W/fo3' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/fillorder32' tests/fillorder_test.c $MAD &&
   '$W/fillorder32' '$W/fo3' > '$W/fo32.txt' &&
   cmp -s '$W/fo.txt' '$W/fo32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk fillorder.arm "fillorder_test as compiled for the unit" \
    "rm -rf '$W/fo4' &&
     mkdir -p '$W/fo4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/fillorder_test.armv5' tests/fillorder_test.c $MAD src/atomics_mt.c &&
     file '$W/arm/fillorder_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/fillorder_test.armv5' '$W/fo4' > '$W/fo_arm.txt' &&
     cmp -s '$W/fo.txt' '$W/fo_arm.txt'"
else need "fillorder.arm: ARMv5 fillorder_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk fillorder.sim "a far hot cue, a big backspin, then reverse, through the player" \
  "rm -rf '$W/fq1' '$W/fq2' '$W/fq3' &&
   python3 -I tests/fillorder_check.py --make '$W/fq1' &&
   cp -r '$W/fq1' '$W/fq2' &&
   cp -r '$W/fq1' '$W/fq3' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 '$W/'\$p --sim /dev/null tests/testdata/sim_fillorder.txt --shots '$W/fq'\$k --unit 0x0d --track '$W/fq'\$k/fo.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/fq'\$k/log 2>&1 &&
     python3 -I tests/fillorder_check.py '$W/fq'\$k/log tests/testdata/sim_fillorder.txt | kept | grep -q '^PASSED' ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk fillorder.sim_arm "the same through the image's player" \
    "rm -rf '$W/fq4' &&
     python3 -I tests/fillorder_check.py --make '$W/fq4' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_fillorder.txt --shots '$W/fq4' --unit 0x0d --track '$W/fq4/fo.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/fq4/log' 2>&1 &&
     python3 -I tests/fillorder_check.py '$W/fq4/log' tests/testdata/sim_fillorder.txt | kept | grep -q '^PASSED'"
else need "fillorder.sim_arm: the fill-order sim through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk silentstop.sim "the silent stop through the player" \
  "rm -rf '$W/ss1' '$W/ss2' '$W/ss3' &&
   python3 -I tests/fillorder_check.py --make '$W/ss1' &&
   cp -r '$W/ss1' '$W/ss2' &&
   cp -r '$W/ss1' '$W/ss3' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 '$W/'\$p --sim /dev/null tests/testdata/sim_silentstop.txt --shots '$W/ss'\$k --unit 0x0d --track '$W/ss'\$k/fo.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ss'\$k/log 2>&1 &&
     python3 -I tests/fillorder_check.py --stop '$W/ss'\$k/log | kept | grep -q '^PASSED' ||
     exit 1;
   done &&
   python3 -I tests/fillorder_check.py --ref '$W/ss1' &&
   MDJ_SIM_REF='$W/ss1/fo.raw' MDJ_SIM_PERIOD=64 '$W/mdj_player' --sim /dev/null tests/testdata/sim_silentstop.txt --shots '$W/ss1' --unit 0x0d --track '$W/ss1/fo.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ss1/log64' 2>&1 &&
   grep -q ' [1-9][0-9]* held by the silent stop.*, self-check ok' '$W/ss1/log64' &&
   rm -f '$W/ss1/fo.raw'"
if [ $QEMU_OK = 1 ]; then
  chk silentstop.sim_arm "the silent stop through the image's player" \
    "rm -rf '$W/ss4' &&
     python3 -I tests/fillorder_check.py --make '$W/ss4' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_silentstop.txt --shots '$W/ss4' --unit 0x0d --track '$W/ss4/fo.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ss4/log' 2>&1 &&
     python3 -I tests/fillorder_check.py --stop '$W/ss4/log' | kept | grep -q '^PASSED'"
else need "silentstop.sim_arm: the silent stop through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk source.decoder_margins "the decoder thread judges its priority by the window's margins" \
  "words 2"
section "the audio thread never prints (release A59, FINDINGS Addendum 82)"
chk aulog.host "aulog_test, host and ASan+UBSan: the audio thread never calls stdio" \
  "rm -rf '$W/au1' '$W/au2' '$W/aumad' &&
   mkdir -p '$W/au1' '$W/au2' '$W/aumad' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/aulog_test' tests/aulog_test.c $MAD -lpthread -lm &&
   '$W/aulog_test' '$W/au1' > '$W/au.txt' 2> '$W/au.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/au.txt' &&
   [ \$(grep -c '^  ok ' '$W/au.txt') = 24 ] &&
   ! grep -q 'FAIL' '$W/au.txt' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/aumad/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/aulog_san' tests/aulog_test.c '$W'/aumad/*.o -lpthread -lm &&
   ASAN_OPTIONS=detect_leaks=1 '$W/aulog_san' '$W/au2' > '$W/au_san.txt' 2> '$W/au_san.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/au_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/au_san.txt') = 24 ] &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/au_san.err'"
chk aulog.x32 "aulog_test as a 32-bit binary" \
  "rm -rf '$W/au3' &&
   mkdir -p '$W/au3' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/aulog32' tests/aulog_test.c $MAD -lpthread -lm &&
   '$W/aulog32' '$W/au3' > '$W/au32.txt' 2> '$W/au32.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/au32.txt' &&
   [ \$(grep -c '^  ok ' '$W/au32.txt') = 24 ]"
if [ $QEMU_OK = 1 ]; then
  chk aulog.arm "aulog_test as compiled for the unit" \
    "rm -rf '$W/au4' &&
     mkdir -p '$W/au4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/aulog_test.armv5' tests/aulog_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     file '$W/arm/aulog_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/aulog_test.armv5' '$W/au4' > '$W/au_arm.txt' 2> '$W/au_arm.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/au_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/au_arm.txt') = 24 ]"
else need "aulog.arm: ARMv5 aulog_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk aulog.ring_tsan "the audio thread's hand-off, race-free under ThreadSanitizer" \
  "rm -rf '$W/au5' &&
   mkdir -p '$W/au5' &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=thread -o '$W/aulog_tsan' tests/aulog_test.c $MAD -lpthread -lm &&
   {
     SA='';
     setarch \$(uname -m) -R true 2>/dev/null &&
     SA=\"setarch \$(uname -m) -R\";
     \$SA '$W/aulog_tsan' '$W/au5' --ring > '$W/au_tsan.txt' 2> '$W/au_tsan.err';
   } &&
   grep -qx 'PASSED: 0 failure(s)' '$W/au_tsan.txt' &&
   [ \$(grep -c '^  ok ' '$W/au_tsan.txt') = 4 ] &&
   ! grep -q ThreadSanitizer '$W/au_tsan.err' '$W/au_tsan.txt'"
chk source.audio_lines "what the audio thread says is printed for it, by the main loop alone, at the end and in a crash too" \
  "words 5"
section "a track's end, the deck lock, the stick's failed writes (release A59, FINDINGS Addendum 82)"
chk trackend.sim "a track whose last frame does not decode ends where the decoder found its end" \
  "head -c \$(( \$(stat -c %s tests/testdata/synth_caseD_lame.mp3) - 200 )) tests/testdata/synth_caseD_lame.mp3 > '$W/eot_cut.mp3' &&
   for p in mdj_player player_san player32; do
     ASAN_OPTIONS=detect_leaks=0 MDJ_SIM_TRACE=1 '$W/'\$p --sim /dev/null tests/testdata/sim_end.txt --track '$W/eot_cut.mp3' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/eot_'\$p.log 2>&1 &&
     [ \$(grep -c '^end of track: nothing to continue with' '$W/eot_'\$p.log) = 1 ] &&
     ! grep -q '^sim: underrun' '$W/eot_'\$p.log ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk trackend.sim_arm "the same through the image's player" \
    "head -c \$(( \$(stat -c %s tests/testdata/synth_caseD_lame.mp3) - 200 )) tests/testdata/synth_caseD_lame.mp3 > '$W/eot_cut4.mp3' &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_end.txt --track '$W/eot_cut4.mp3' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/eot_arm.log' 2>&1 &&
     [ \$(grep -c '^end of track: nothing to continue with' '$W/eot_arm.log') = 1 ] &&
     ! grep -q '^sim: underrun' '$W/eot_arm.log'"
else need "trackend.sim_arm: the end-of-track sim through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk noinline.host "the player's shared helpers stay out of line in the host and 32-bit players" \
  "python3 -I tests/noinline_check.py '$W/mdj_player' '$W/player_san' '$W/player32' > '$W/noinl.txt' 2>&1 &&
   grep -qx PASSED '$W/noinl.txt' &&
   [ \$(grep -c '^ok ' '$W/noinl.txt') = 3 ]"
chk noinline.arm "the player's shared helpers stay out of line as compiled for the unit" \
  "$PLAYER_ARM_C -DHAVE_CONFIG_H -Isrc/mp3 -c -o '$W/arm/mdj_player_ni.o' src/mdj_player.c &&
   python3 -I tests/noinline_check.py '$W/arm/mdj_player_ni.o' > '$W/noinl4.txt' 2>&1 &&
   grep -qx PASSED '$W/noinl4.txt'"
chk decksnap.host "the screen's copy of the deck leaves out the keylock's staging block" \
  "rm -rf '$W/dso' &&
   mkdir -p '$W/dso' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/dso/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/decksnap' tests/decksnap_test.c $MAD -lpthread -lm &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/decksnap_san' tests/decksnap_test.c '$W/dso/'*.o -lpthread -lm &&
   for b in decksnap decksnap_san; do
     '$W/'\$b tests/testdata > '$W/'\$b.txt 2> '$W/'\$b.err &&
     grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.txt &&
     [ \$(grep -c '^  ok ' '$W/'\$b.txt) = 2 ] ||
     exit 1;
   done"
chk decksnap.x32 "decksnap_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/decksnap32' tests/decksnap_test.c $MAD -lpthread -lm &&
   '$W/decksnap32' tests/testdata > '$W/decksnap32.txt' 2> '$W/decksnap32.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/decksnap32.txt' &&
   [ \$(grep -c '^  ok ' '$W/decksnap32.txt') = 2 ]"
if [ $QEMU_OK = 1 ]; then
  chk decksnap.arm "decksnap_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/decksnap.armv5' tests/decksnap_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/decksnap.armv5' tests/testdata > '$W/decksnap_arm.txt' 2> '$W/decksnap_arm.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/decksnap_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/decksnap_arm.txt') = 2 ]"
else need "decksnap.arm: ARMv5 decksnap_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk lockalloc.host "nothing is allocated or freed while the deck lock is held" \
  "rm -rf '$W/lao' '$W/lash' &&
   mkdir -p '$W/lao' '$W/lash' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/lao/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/lockalloc' tests/lockalloc_test.c $MAD -lpthread -lm &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/lockalloc_san' tests/lockalloc_test.c '$W/lao/'*.o -lpthread -lm &&
   for b in lockalloc lockalloc_san; do
     '$W/'\$b --unit tests/testdata > '$W/'\$b.u.txt 2> '$W/'\$b.u.err &&
     grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.u.txt &&
     [ \$(grep -c '^  ok ' '$W/'\$b.u.txt) = 17 ] ||
     exit 1;
     for s in sim_session sim_cues; do
       '$W/'\$b --sim /dev/null tests/testdata/\$s.txt --shots '$W/lash' --track tests/testdata/synth_caseD_lame.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/'\$b.\$s.txt 2> '$W/'\$b.\$s.err &&
       grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.\$s.txt ||
       exit 1;
     done;
   done"
chk lockalloc.x32 "lockalloc_test as a 32-bit binary" \
  "rm -rf '$W/lash32' &&
   mkdir -p '$W/lash32' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/lockalloc32' tests/lockalloc_test.c $MAD -lpthread -lm &&
   '$W/lockalloc32' --unit tests/testdata > '$W/lockalloc32.u.txt' 2> '$W/lockalloc32.u.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc32.u.txt' &&
   [ \$(grep -c '^  ok ' '$W/lockalloc32.u.txt') = 17 ] &&
   for s in sim_session sim_cues; do
     '$W/lockalloc32' --sim /dev/null tests/testdata/\$s.txt --shots '$W/lash32' --track tests/testdata/synth_caseD_lame.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/lockalloc32.'\$s.txt 2> '$W/lockalloc32.'\$s.err &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc32.'\$s.txt ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk lockalloc.arm "lockalloc_test as compiled for the unit" \
    "rm -rf '$W/lash4' &&
     mkdir -p '$W/lash4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/lockalloc.armv5' tests/lockalloc_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/lockalloc.armv5' --unit tests/testdata > '$W/lockalloc_arm.u.txt' 2> '$W/lockalloc_arm.u.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc_arm.u.txt' &&
     [ \$(grep -c '^  ok ' '$W/lockalloc_arm.u.txt') = 17 ] &&
     for s in sim_session sim_cues; do
       qemu-arm-static '$W/arm/lockalloc.armv5' --sim /dev/null tests/testdata/\$s.txt --shots '$W/lash4' --track tests/testdata/synth_caseD_lame.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/lockalloc_arm.'\$s.txt 2> '$W/lockalloc_arm.'\$s.err &&
       grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc_arm.'\$s.txt ||
       exit 1;
     done"
else need "lockalloc.arm: ARMv5 lockalloc_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk stickmount.host "the stick's failed writes, without a library, in three builds" \
  "rm -rf '$W/smo' '$W/smt' &&
   mkdir -p '$W/smo' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/smo/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/smo/host' tests/stickmount_test.c $MAD -lpthread -lm &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/smo/san' tests/stickmount_test.c '$W/smo/'*.o -lpthread -lm &&
   $X32 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/smo/x32' tests/stickmount_test.c $MAD -lpthread -lm &&
   for b in host san x32; do
     rm -rf '$W/smt' &&
     mkdir -p '$W/smt' &&
     '$W/smo/'\$b --synthetic tests/testdata '$W/smt' '$W/smo/'\$b.log > '$W/smo/'\$b.out 2>&1 &&
     grep -qx 'PASSED (13 checks)' '$W/smo/'\$b.out ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk stickmount.arm "the same as compiled for the unit" \
    "rm -rf '$W/smt4' &&
     mkdir -p '$W/smt4' &&
     $ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/stickmount.armv5' tests/stickmount_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/stickmount.armv5' --synthetic tests/testdata '$W/smt4' '$W/smt4.log' > '$W/smt4.out' 2>&1 &&
     grep -qx 'PASSED (13 checks)' '$W/smt4.out'"
else need "stickmount.arm: ARMv5 stickmount_test --synthetic (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
if [ -n "${MDJ_REAL:-}" ] && [ -f "$MDJ_REAL/stick/PIONEER/rekordbox/export.pdb" ]; then
  RL="$(readlink -f "$MDJ_REAL")"
  chk stickmount.real "the stick's failed writes through the mounts" \
    "rm -rf '$W/smm' &&
     mkdir -p '$W/smm/stick/PIONEER/rekordbox' &&
     ln -s '$RL/stick/PIONEER/rekordbox/export.pdb' '$W/smm/stick/PIONEER/rekordbox/export.pdb' &&
     for b in host san x32; do
       rm -rf '$W/smm/w' &&
       mkdir -p '$W/smm/w' &&
       '$W/smo/'\$b '$W/smm/stick' '$W/smm/w' '$W/smm/'\$b.log > '$W/smm/'\$b.out 2>&1 &&
       grep -qx 'PASSED (13 checks)' '$W/smm/'\$b.out ||
       exit 1;
     done"
  if [ $QEMU_OK = 1 ]; then
    chk stickmount.real_arm "the same as compiled for the unit" \
      "rm -rf '$W/smm4' &&
       mkdir -p '$W/smm4/stick/PIONEER/rekordbox' '$W/smm4/w' &&
       ln -s '$RL/stick/PIONEER/rekordbox/export.pdb' '$W/smm4/stick/PIONEER/rekordbox/export.pdb' &&
       qemu-arm-static '$W/arm/stickmount.armv5' '$W/smm4/stick' '$W/smm4/w' '$W/smm4.log' > '$W/smm4.out' 2>&1 &&
       grep -qx 'PASSED (13 checks)' '$W/smm4.out'"
  else need "stickmount.real_arm: ARMv5 stickmount_test STICK (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
  chk lockalloc.real "no allocation under the deck lock in the real stick's sessions" \
    "for b in lockalloc lockalloc_san lockalloc32; do
       p=27221;
       [ \$b = lockalloc_san ] &&
       p=27222;
       [ \$b = lockalloc32 ] &&
       p=27223;
       rm -rf '$W/las' &&
       mkdir -p '$W/las/empty' '$W/las/shots' &&
       cp -a '$RL/stick' '$W/las/served' &&
       cp -a '$RL/stick' '$W/las/usb' &&
       cp -a '$RL/stick' '$W/las/s900' &&
       python3 -I tests/mdj900_check.py --prepare '$W/las/s900' '$RL/stick' > /dev/null &&
       '$W/'\$b --sim /dev/null tests/testdata/sim_link.txt --shots '$W/las/shots' --stick '$W/las/empty' --link-serve '$W/las/served' \$p --link-peer \$p > '$W/'\$b.link.txt 2> '$W/'\$b.link.err &&
       grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.link.txt &&
       '$W/'\$b --sim /dev/null tests/testdata/sim_usb.txt --stick '$W/las/usb' --shots '$W/las/shots' > '$W/'\$b.usb.txt 2> '$W/'\$b.usb.err &&
       grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.usb.txt &&
       MDJ_SIM_TRACE=1 '$W/'\$b --sim /dev/null tests/testdata/sim_900.txt --shots '$W/las/shots' --save-cues --unit 0x05 --stick '$W/las/s900' > '$W/'\$b.900.txt 2> '$W/'\$b.900.err &&
       grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.900.txt ||
       exit 1;
     done;
     rm -rf '$W/las'"
  if [ $QEMU_OK = 1 ]; then
    chk lockalloc.real_arm "the same as compiled for the unit" \
      "rm -rf '$W/las4' &&
       mkdir -p '$W/las4/empty' '$W/las4/shots' &&
       cp -a '$RL/stick' '$W/las4/served' &&
       cp -a '$RL/stick' '$W/las4/usb' &&
       cp -a '$RL/stick' '$W/las4/s900' &&
       python3 -I tests/mdj900_check.py --prepare '$W/las4/s900' '$RL/stick' > /dev/null &&
       qemu-arm-static '$W/arm/lockalloc.armv5' --sim /dev/null tests/testdata/sim_link.txt --shots '$W/las4/shots' --stick '$W/las4/empty' --link-serve '$W/las4/served' 27224 --link-peer 27224 > '$W/lockalloc_arm.link.txt' 2> '$W/lockalloc_arm.link.err' &&
       grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc_arm.link.txt' &&
       qemu-arm-static '$W/arm/lockalloc.armv5' --sim /dev/null tests/testdata/sim_usb.txt --stick '$W/las4/usb' --shots '$W/las4/shots' > '$W/lockalloc_arm.usb.txt' 2> '$W/lockalloc_arm.usb.err' &&
       grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc_arm.usb.txt' &&
       MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/lockalloc.armv5' --sim /dev/null tests/testdata/sim_900.txt --shots '$W/las4/shots' --save-cues --unit 0x05 --stick '$W/las4/s900' > '$W/lockalloc_arm.900.txt' 2> '$W/lockalloc_arm.900.err' &&
       grep -qx 'PASSED: 0 failure(s)' '$W/lockalloc_arm.900.txt' &&
       rm -rf '$W/las4'"
  else need "lockalloc.real_arm: the real sessions through ARMv5 lockalloc_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
else pskip "stickmount.real to lockalloc.real_arm (4 checks): the stick fixes through the mounts and the real sessions with the deck lock counted (FINDINGS Addendum 82 §10-§12): MDJ_REAL with its stick/ layout"; fi
chk diag.host "diag_test, host and ASan+UBSan: the diagnostics leave cpuinfo_cur_freq unread" \
  "rm -rf '$W/dg' '$W/dgs' &&
   mkdir -p '$W/dg' '$W/dgs' &&
   gcc -O2 -std=gnu11 -Isrc -o '$W/diag_test' tests/diag_test.c &&
   gcc -O1 -g -std=gnu11 -Isrc -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/diag_san' tests/diag_test.c &&
   '$W/diag_test' '$W/dg' > '$W/diag.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/diag.txt' &&
   [ \$(grep -c '^  ok ' '$W/diag.txt') = 3 ] &&
   '$W/diag_san' '$W/dgs' > '$W/diag_san.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/diag_san.txt' &&
   [ \$(grep -c '^  ok ' '$W/diag_san.txt') = 3 ]"
chk diag.x32 "diag_test as a 32-bit binary" \
  "rm -rf '$W/dg3' &&
   mkdir -p '$W/dg3' &&
   $X32 -Isrc -o '$W/diag32' tests/diag_test.c &&
   '$W/diag32' '$W/dg3' > '$W/diag32.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/diag32.txt' &&
   [ \$(grep -c '^  ok ' '$W/diag32.txt') = 3 ]"
if [ $QEMU_OK = 1 ]; then
  chk diag.arm "diag_test as compiled for the unit" \
    "rm -rf '$W/dg4' &&
     mkdir -p '$W/dg4' &&
     $ARM -Isrc -o '$W/arm/diag.armv5' tests/diag_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/diag.armv5' '$W/dg4' > '$W/diag_arm.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/diag_arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/diag_arm.txt') = 3 ]"
else need "diag.arm: ARMv5 diag_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"
section "the scripts, the delivery, mdj_netd's process list (release A59, FINDINGS Addendum 82)"
chk scripts.parse "every shell script parses with this machine's shells" \
  "if public_copy; then
     n='36 scripts (24 under bash -n, 12 under dash -n';
     else n='41 scripts (28 under bash -n, 13 under dash -n'; fi;
     python3 -I tools/shparse_check.py '$ROOT' > '$W/shp.txt' 2>&1 &&
     grep -qx \"SHELL PARSE PASSED: \$n)\" '$W/shp.txt'"
if [ $QEMU_OK = 1 ]; then
  chk scripts.parse_box "the boot path's scripts parse under the box's own ash" \
    "if public_copy; then
       n='36 scripts (24 under bash -n, 12 under dash -n';
       else n='41 scripts (28 under bash -n, 13 under dash -n'; fi;
       python3 -I tools/shparse_check.py '$ROOT' --busybox '$BBROOT' > '$W/shpb.txt' 2>&1 &&
       grep -q \"^SHELL PARSE PASSED: \$n; the boot path's 4 also under the box's BusyBox ash)\\\$\" '$W/shpb.txt' &&
       python3 -I tools/shparse_check.py --selftest --busybox '$BBROOT' > '$W/shps.txt' 2>&1 &&
       grep -qx 'SHELL PARSE SELFTEST PASSED (7 plants, 3 clean)' '$W/shps.txt'"
else need "scripts.parse_box: the boot path's scripts under the box's BusyBox ash and the parse check's selftest (qemu-arm-static cannot run the box's ARM binaries here — see section 8)"; fi
chk release.finish "the finish script refuses every bad run and packs a good one right" \
  "bash release/finish_test.sh '$W/fin' > '$W/fin.txt' 2>&1 &&
   grep -qx 'FINISH TESTS PASSED: 31 checks' '$W/fin.txt'"
cd player
chk netd.procs "mdj_netd finds the player on the stock kernel's /proc" \
  "gcc -O2 -std=gnu11 -Wall -Werror -shared -fPIC -o '$W/nocomm_shim.so' tests/nocomm_shim.c -ldl &&
   python3 -I tests/netd_test.py '$W/mdj_netd' --nocomm '$W/nocomm_shim.so' > '$W/netd_nc.txt' 2>&1 &&
   grep -q 'ALL NETD TESTS PASSED' '$W/netd_nc.txt' &&
   grep -q 'ok   host/no-comm: RESTART SIGTERMs the player' '$W/netd_nc.txt' &&
   gcc -O1 -g -std=gnu11 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/netd_san' onbox/mdj_netd.c &&
   python3 -I tests/netd_test.py '$W/netd_san' --nocomm-only '$W/nocomm_shim.so' > '$W/netd_ncs.txt' 2>&1 &&
   grep -q 'ALL NETD TESTS PASSED (0 failure(s))' '$W/netd_ncs.txt' &&
   grep -q 'ok   host/no-comm: the beacon names' '$W/netd_ncs.txt'"
chk netd.procs_x32 "the same as a 32-bit binary" \
  "$X32 -o '$W/netd32' onbox/mdj_netd.c &&
   python3 -I tests/netd_test.py --nocomm-trace qemu-i386-static '$W/netd32' > '$W/netd_nc32.txt' 2>&1 &&
   grep -q 'ALL NETD TESTS PASSED (0 failure(s))' '$W/netd_nc32.txt' &&
   grep -q 'ok   static/no-comm: no /proc/PID/comm opened' '$W/netd_nc32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk netd.procs_arm "the same with the image's mdj_netd" \
    "python3 -I tests/netd_test.py --nocomm-trace qemu-arm-static '$W/arm/mdj_netd.armv5' > '$W/netd_ncarm.txt' 2>&1 &&
     grep -q 'ALL NETD TESTS PASSED (0 failure(s))' '$W/netd_ncarm.txt' &&
     grep -q 'ok   static/no-comm: the process list read through /proc/PID/stat' '$W/netd_ncarm.txt'"
else need "netd.procs_arm: the ARMv5 mdj_netd's process list (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"
section "the library's names, the diagnostics (release A59, FINDINGS Addendum 82)"
chk library.pins_self "the library's pinned values: handed out as pinned, refused when changed" \
  "python3 -I player/tests/libpin.py --selftest '$PDB' > '$W/libpin_st.txt';
   s=\$?;
   grep -v '^  ok  ' '$W/libpin_st.txt' | tail -5;
   [ \$s = 0 ] &&
   [ \$(grep -c '^  ok  ' '$W/libpin_st.txt') = 14 ] &&
   tail -1 '$W/libpin_st.txt' | grep -qx 'LIBPIN SELFTEST PASSED (13 values)'"
chk library.scan_self "the library scan finds each planted name" \
  "python3 -I player/tests/libscan.py --selftest '$PDB' > '$W/libscan_st.txt';
   s=\$?;
   grep -v '^  ok  ' '$W/libscan_st.txt' | tail -5;
   [ \$s = 0 ] &&
   [ \$(grep -c '^  ok  ' '$W/libscan_st.txt') = 59 ] &&
   tail -1 '$W/libscan_st.txt' | grep -qx 'LIBSCAN SELFTEST PASSED (36 plants, 23 checks)'"
chk library.scan "the gate's own files name nothing of Sander's library" \
  "python3 -I player/tests/libscan.py '$PDB' '$ROOT' > '$W/libscan.txt';
   s=\$?;
   tail -5 '$W/libscan.txt';
   if public_copy; then
     want='^LIBSCAN CLEAN (the public copy: 19 term and 1 line allowances, each used; 16 line allowances withdrawn, of the files the export redacts; ';
     else want='^LIBSCAN CLEAN (19 term and 17 line allowances, each used; '; fi;
     [ \$s = 0 ] &&
     tail -1 '$W/libscan.txt' | grep -q \"\$want\""
chk private.self "a line and a file that name the library are known as such, and neither is printed" \
  "python3 -I -B tools/gate_private.py --selftest '$PDB' > '$W/private_self.txt' 2>&1 &&
   says '$W/private_self.txt' 'PRIVATE SELFTEST PASSED: 24 cases'"
cd player
chk stickmount.diag "the first-boot diagnostics on a stick the player cannot make writable" \
  "rm -rf '$W/sdo' '$W/sdt' &&
   mkdir -p '$W/sdo' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/sdo/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/sdo/host' tests/stickmount_test.c $MAD -lpthread -lm &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/sdo/san' tests/stickmount_test.c '$W/sdo/'*.o -lpthread -lm &&
   $X32 -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/sdo/x32' tests/stickmount_test.c $MAD -lpthread -lm &&
   for b in host san x32; do
     rm -rf '$W/sdt' &&
     mkdir -p '$W/sdt' &&
     '$W/sdo/'\$b --diag '$W/sdt' '$W/sdo/'\$b.log > '$W/sdo/'\$b.out 2>&1 &&
     grep -qx 'PASSED (4 checks)' '$W/sdo/'\$b.out ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk stickmount.diag_arm "the same as compiled for the unit" \
    "rm -rf '$W/sdt4' &&
     mkdir -p '$W/sdt4' '$W/arm' &&
     $ARM -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/arm/stickmount_diag.armv5' tests/stickmount_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/stickmount_diag.armv5' --diag '$W/sdt4' '$W/sdt4.log' > '$W/sdt4.out' 2>&1 &&
     grep -qx 'PASSED (4 checks)' '$W/sdt4.out'"
else need "stickmount.diag_arm: ARMv5 stickmount_test --diag (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"
section "the panel's refresh, the cue pre-rolls, the jump plan (test players 6e to 6f2, FINDINGS Addenda 84 to 86)"
cd player
chk refresh_retry.host "the panel's refresh measured again when the start's measurement was refused" \
  "rm -rf '$W/rr' &&
   mkdir -p '$W/rr' &&
   gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/rr/rr' tests/refresh_retry_test.c -lm &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/rr/rr_san' tests/refresh_retry_test.c -lm &&
   '$W/rr/rr' > '$W/rr/host.txt' 2> '$W/rr/host.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rr/host.txt' &&
   [ \$(grep -c '^  ok ' '$W/rr/host.txt') = 33 ] &&
   '$W/rr/rr_san' > '$W/rr/san.txt' 2> '$W/rr/san.err' &&
   cmp -s '$W/rr/host.txt' '$W/rr/san.txt'"
chk refresh_retry.x32 "refresh_retry_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/rr/rr32' tests/refresh_retry_test.c -lm &&
   '$W/rr/rr32' > '$W/rr/x32.txt' 2> '$W/rr/x32.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/rr/x32.txt' &&
   [ \$(grep -c '^  ok ' '$W/rr/x32.txt') = 33 ] &&
   cmp -s '$W/rr/host.txt' '$W/rr/x32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk refresh_retry.arm "refresh_retry_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/refresh_retry.armv5' tests/refresh_retry_test.c src/atomics_mt.c -lm &&
     file '$W/arm/refresh_retry.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/refresh_retry.armv5' > '$W/rr/arm.txt' 2> '$W/rr/arm.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/rr/arm.txt' &&
     [ \$(grep -c '^  ok ' '$W/rr/arm.txt') = 33 ] &&
     cmp -s '$W/rr/host.txt' '$W/rr/arm.txt'"
else need "refresh_retry.arm: ARMv5 refresh_retry_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk source.refresh_retry "the refresh is measured again only through app_fb_retry, which asks the deck under its lock" \
  "words 4"
chk preroll.host "preroll_test, host and ASan+UBSan: the cues keep 4 s before their point" \
  "rm -rf '$W/pr1' '$W/pr2' '$W/prmad' &&
   mkdir -p '$W/pr1' '$W/pr2' '$W/prmad' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/preroll_test' tests/preroll_test.c $MAD -lm -lpthread &&
   '$W/preroll_test' '$W/pr1' tests/testdata > '$W/pr.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/pr.txt' &&
   [ \$(grep -c '^  ok' '$W/pr.txt') = 23 ] &&
   ! grep -q 'FAIL' '$W/pr.txt' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/prmad/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/preroll_san' tests/preroll_test.c '$W'/prmad/*.o -lm -lpthread &&
   ASAN_OPTIONS=detect_leaks=1 '$W/preroll_san' '$W/pr2' tests/testdata > '$W/pr_san.txt' 2> '$W/pr_san.err' &&
   cmp -s '$W/pr.txt' '$W/pr_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/pr_san.err'"
chk preroll.x32 "preroll_test as a 32-bit binary" \
  "rm -rf '$W/pr3' &&
   mkdir -p '$W/pr3' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/preroll32' tests/preroll_test.c $MAD &&
   '$W/preroll32' '$W/pr3' tests/testdata > '$W/pr32.txt' &&
   cmp -s '$W/pr.txt' '$W/pr32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk preroll.arm "preroll_test as compiled for the unit" \
    "rm -rf '$W/pr4' &&
     mkdir -p '$W/pr4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/preroll_test.armv5' tests/preroll_test.c $MAD src/atomics_mt.c &&
     file '$W/arm/preroll_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/preroll_test.armv5' '$W/pr4' tests/testdata > '$W/pr_arm.txt' &&
     cmp -s '$W/pr.txt' '$W/pr_arm.txt'"
else need "preroll.arm: ARMv5 preroll_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk framerec.host "framerec_test, host and ASan+UBSan: the per-frame record" \
  "rm -rf '$W/fr1' '$W/fr2' &&
   mkdir -p '$W/fr1' '$W/fr2' &&
   gcc -O2 -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -Isrc -o '$W/framerec_test' tests/framerec_test.c &&
   '$W/framerec_test' '$W/fr1' > '$W/fr.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/fr.txt' &&
   [ \$(grep -c '^  ok' '$W/fr.txt') = 4 ] &&
   ! grep -q 'FAIL' '$W/fr.txt' &&
   python3 -I -B ../tools/mdj_framerec.py '$W/fr1/fr_synth.bin' --seconds > '$W/fr_tool.txt' &&
   cmp -s '$W/fr_tool.txt' tests/testdata/framerec_expected.txt &&
   gcc -O1 -g -std=gnu11 -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/framerec_san' tests/framerec_test.c &&
   ASAN_OPTIONS=detect_leaks=1 '$W/framerec_san' '$W/fr2' > '$W/fr_san.txt' 2> '$W/fr_san.err' &&
   cmp -s '$W/fr.txt' '$W/fr_san.txt' &&
   cmp -s '$W/fr1/fr_synth.bin' '$W/fr2/fr_synth.bin' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/fr_san.err'"
chk framerec.x32 "framerec_test as a 32-bit binary" \
  "rm -rf '$W/fr3' &&
   mkdir -p '$W/fr3' &&
   $X32 -Isrc -o '$W/framerec32' tests/framerec_test.c &&
   '$W/framerec32' '$W/fr3' > '$W/fr32.txt' &&
   cmp -s '$W/fr.txt' '$W/fr32.txt' &&
   cmp -s '$W/fr1/fr_synth.bin' '$W/fr3/fr_synth.bin'"
if [ $QEMU_OK = 1 ]; then
  chk framerec.arm "framerec_test as compiled for the unit" \
    "rm -rf '$W/fr4' &&
     mkdir -p '$W/fr4' &&
     $ARM -Isrc -o '$W/arm/framerec_test.armv5' tests/framerec_test.c src/atomics_mt.c &&
     file '$W/arm/framerec_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/framerec_test.armv5' '$W/fr4' > '$W/fr_arm.txt' &&
     cmp -s '$W/fr.txt' '$W/fr_arm.txt' &&
     cmp -s '$W/fr1/fr_synth.bin' '$W/fr4/fr_synth.bin'"
else need "framerec.arm: ARMv5 framerec_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk jumpplan.sim "the jump plan through the player" \
  "rm -rf '$W/jp1' '$W/jp2' '$W/jp3' &&
   python3 -I tests/fillorder_check.py --make '$W/jp1' &&
   cp -r '$W/jp1' '$W/jp2' &&
   cp -r '$W/jp1' '$W/jp3' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 '$W/'\$p --sim /dev/null tests/testdata/sim_jumpplan.txt --shots '$W/jp'\$k --unit 0x0d --track '$W/jp'\$k/fo.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/jp'\$k/log 2>&1 &&
     python3 -I -B tests/jumpplan_check.py '$W/jp'\$k/log '$W/jp'\$k | kept | grep -q '^PASSED' ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk jumpplan.sim_arm "the jump plan through the image's player" \
    "rm -rf '$W/jp4' &&
     python3 -I tests/fillorder_check.py --make '$W/jp4' &&
     MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_jumpplan.txt --shots '$W/jp4' --unit 0x0d --track '$W/jp4/fo.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/jp4/log' 2>&1 &&
     python3 -I -B tests/jumpplan_check.py '$W/jp4/log' '$W/jp4' | kept | grep -q '^PASSED'"
else need "jumpplan.sim_arm: the jump plan through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk source.jump_plan "the decoder's part of the jump plan, and the record's words between the threads" \
  "words 14"
chk jumpplan.part2 "the jump plan's second part through the player" \
  "rm -rf '$W/jq0' '$W/jq1'* '$W/jq2'* '$W/jq3'* &&
   python3 -I tests/fillorder_check.py --make '$W/jq0' &&
   python3 -I -B tests/jumpplan_check.py --make '$W/jq0' &&
   for b in 1:mdj_player 2:player_san 3:player32; do
     k=\${b%%:*};
     p=\${b#*:};
     for u in 0x0d 0x05; do
       g='';
       if [ \$u = 0x05 ]; then g=--glass; fi;
       d='$W/jq'\$k\$u;
       cp -r '$W/jq0' \$d &&
       MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 '$W/'\$p --sim /dev/null tests/testdata/sim_jumpplan2.txt --shots \$d --unit \$u --track \$d/fo.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > \$d/log 2>&1 &&
       python3 -I -B tests/jumpplan_check.py --part2 \$d/log \$g | kept | grep -q '^PASSED' ||
       exit 1;
     done;
   done"
if [ $QEMU_OK = 1 ]; then
  chk jumpplan.part2_arm "the jump plan's second part through the image's player" \
    "rm -rf '$W/jq4'* &&
     python3 -I tests/fillorder_check.py --make '$W/jq4' &&
     python3 -I -B tests/jumpplan_check.py --make '$W/jq4' &&
     for u in 0x0d 0x05; do
       g='';
       if [ \$u = 0x05 ]; then g=--glass; fi;
       d='$W/jq4'\$u;
       cp -r '$W/jq4' \$d &&
       MDJ_SIM_TRACE=1 MDJ_SIM_PERIOD=512 MDJ_SIM_FPS=30 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_jumpplan2.txt --shots \$d --unit \$u --track \$d/fo.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > \$d/log 2>&1 &&
       python3 -I -B tests/jumpplan_check.py --part2 \$d/log \$g | kept | grep -q '^PASSED' ||
       exit 1;
     done"
else need "jumpplan.part2_arm: the jump plan's second part through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk source.jump_plan_fixes "the decoder's thread and its rule: who hurries it, and when no more" \
  "words 9"
chk source.thread_counts "the reader's and the audio thread's own counts are read outside the deck lock" \
  "words 17"
chk source.plays_backwards "the decoder is told when the deck plays backwards" \
  "words 9"
cd "$ROOT"
section "the pin check on the public copy (release A60, FINDINGS Addendum 87)"
chk release.pins_test "the pin check on synthetic trees, the full tree and the public copy" \
  "python3 -I -B release/check_pins_test.py '$W/cpt' > '$W/cpt.txt' 2>&1;
   r=\$?;
   cat '$W/cpt.txt';
   [ \$r = 0 ] &&
   [ \"\$(tail -n 1 '$W/cpt.txt')\" = 'CHECK_PINS TESTS PASSED: 36 cases' ] &&
   [ \$(grep -c '^  ok ' '$W/cpt.txt') = 36 ] &&
   [ ! -e '$W/cpt' ]"

section "the CDJ's audible pause (test player 6g, FINDINGS Addendum 90)"
cd player
chk pause.host "pause_test, host and ASan+UBSan: the CDJ's audible pause in the deck" \
  "rm -rf '$W/pz1' '$W/pz2' '$W/pzmad' &&
   mkdir -p '$W/pz1' '$W/pz2' '$W/pzmad' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/pause_test' tests/pause_test.c $MAD -lm &&
   '$W/pause_test' '$W/pz1' > '$W/pz.txt' &&
   grep -qx 'PASSED: 0 failure(s) (59 checks)' '$W/pz.txt' &&
   [ \$(grep -c '^  ok' '$W/pz.txt') = 59 ] &&
   ! grep -q 'FAIL' '$W/pz.txt' &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/pzmad/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/pause_san' tests/pause_test.c '$W'/pzmad/*.o -lm &&
   ASAN_OPTIONS=detect_leaks=1 '$W/pause_san' '$W/pz2' > '$W/pz_san.txt' 2> '$W/pz_san.err' &&
   cmp -s '$W/pz.txt' '$W/pz_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/pz_san.err'"
chk pause.x32 "pause_test as a 32-bit binary" \
  "rm -rf '$W/pz3' &&
   mkdir -p '$W/pz3' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/pause32' tests/pause_test.c $MAD &&
   '$W/pause32' '$W/pz3' > '$W/pz32.txt' &&
   cmp -s '$W/pz.txt' '$W/pz32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk pause.arm "pause_test as compiled for the unit" \
    "rm -rf '$W/pz4' &&
     mkdir -p '$W/pz4' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/pause_test.armv5' tests/pause_test.c $MAD src/atomics_mt.c &&
     file '$W/arm/pause_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/pause_test.armv5' '$W/pz4' > '$W/pz_arm.txt' &&
     cmp -s '$W/pz.txt' '$W/pz_arm.txt'"
else need "pause.arm: ARMv5 pause_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk pause.sim "the CDJ's audible pause through the player, in three builds" \
  "rm -rf '$W/ps' &&
   mkdir -p '$W/ps' &&
   python3 -I tests/pause_check.py --make '$W/ps' > /dev/null &&
   for b in mdj_player player_san player32; do
     for r in 44 48; do
       MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/ps/'\$b\$r.raw tests/testdata/sim_pause.txt --shots '$W/ps' --unit 0x0d --track '$W/ps/p'\$r.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps/'\$b\$r.log 2>&1 ||
       exit 1;
     done;
     python3 -I tests/pause_check.py '$W/ps/'\$b'44.log' '$W/ps/'\$b'44.raw' tests/testdata/sim_pause.txt > '$W/ps/'\$b'44.chk' &&
     grep -qx 'PASSED: 17 checks' '$W/ps/'\$b'44.chk' &&
     python3 -I tests/pause_check.py '$W/ps/'\$b'48.log' '$W/ps/'\$b'48.raw' tests/testdata/sim_pause.txt --48 > '$W/ps/'\$b'48.chk' &&
     grep -qx 'PASSED: 3 checks' '$W/ps/'\$b'48.chk' &&
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/ps/'\$b'lon.raw' tests/testdata/sim_pause_load.txt --shots '$W/ps' --unit 0x0d --track '$W/ps/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps/'\$b'lon.log' 2>&1 &&
     python3 -I tests/pause_check.py '$W/ps/'\$b'lon.log' '$W/ps/'\$b'lon.raw' tests/testdata/sim_pause_load.txt --load on > '$W/ps/'\$b'lon.chk' &&
     grep -qx 'PASSED: 2 checks' '$W/ps/'\$b'lon.chk' &&
     printf 'auto_cue=0\n' > '$W/ps/'\$b'acoff.txt' &&
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/ps/'\$b'loff.raw' tests/testdata/sim_pause_loadoff.txt --shots '$W/ps' --unit 0x0d --settings '$W/ps/'\$b'acoff.txt' --track '$W/ps/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps/'\$b'loff.log' 2>&1 &&
     python3 -I tests/pause_check.py '$W/ps/'\$b'loff.log' '$W/ps/'\$b'loff.raw' tests/testdata/sim_pause_loadoff.txt --load off > '$W/ps/'\$b'loff.chk' &&
     grep -qx 'PASSED: 8 checks' '$W/ps/'\$b'loff.chk' ||
     exit 1;
   done &&
   for r in 44 48 lon loff; do
     cmp '$W/ps/mdj_player'\$r.raw '$W/ps/player_san'\$r.raw &&
     cmp '$W/ps/mdj_player'\$r.raw '$W/ps/player32'\$r.raw ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk pause.sim_arm "the CDJ's audible pause through the image's player" \
    "rm -rf '$W/ps4' &&
     mkdir -p '$W/ps4' &&
     python3 -I tests/pause_check.py --make '$W/ps4' > /dev/null &&
     for r in 44 48; do
       MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ps4/a'\$r.raw tests/testdata/sim_pause.txt --shots '$W/ps4' --unit 0x0d --track '$W/ps4/p'\$r.wav tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps4/a'\$r.log 2>&1 ||
       exit 1;
     done &&
     python3 -I tests/pause_check.py '$W/ps4/a44.log' '$W/ps4/a44.raw' tests/testdata/sim_pause.txt | kept | grep -qx 'PASSED: 17 checks' &&
     python3 -I tests/pause_check.py '$W/ps4/a48.log' '$W/ps4/a48.raw' tests/testdata/sim_pause.txt --48 | kept | grep -qx 'PASSED: 3 checks' &&
     cmp '$W/ps4/a44.raw' '$W/ps/mdj_player44.raw' &&
     cmp '$W/ps4/a48.raw' '$W/ps/mdj_player48.raw' &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ps4/alon.raw' tests/testdata/sim_pause_load.txt --shots '$W/ps4' --unit 0x0d --track '$W/ps4/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps4/alon.log' 2>&1 &&
     python3 -I tests/pause_check.py '$W/ps4/alon.log' '$W/ps4/alon.raw' tests/testdata/sim_pause_load.txt --load on | kept | grep -qx 'PASSED: 2 checks' &&
     printf 'auto_cue=0\n' > '$W/ps4/acoff.txt' &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ps4/aloff.raw' tests/testdata/sim_pause_loadoff.txt --shots '$W/ps4' --unit 0x0d --settings '$W/ps4/acoff.txt' --track '$W/ps4/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/ps4/aloff.log' 2>&1 &&
     python3 -I tests/pause_check.py '$W/ps4/aloff.log' '$W/ps4/aloff.raw' tests/testdata/sim_pause_loadoff.txt --load off | kept | grep -qx 'PASSED: 8 checks' &&
     cmp '$W/ps4/alon.raw' '$W/ps/mdj_playerlon.raw' &&
     cmp '$W/ps4/aloff.raw' '$W/ps/mdj_playerloff.raw'"
else need "pause.sim_arm: the CDJ's audible pause through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk transport.play_on_loop "transport_test: PLAY with SYNC onto a loop the deck stands on" \
  "sed -n '/^\[8\]/,/^TRANSPORT TEST/p' '$W/transport_test.out' > '$W/tt8.txt';
   [ \$(grep -c '^  ok' '$W/tt8.txt') = 8 ] &&
   ! grep -q 'FAIL' '$W/tt8.txt'"
chk deck.rev_heard "deck_test: REV with keylock, the heard position" \
  "sed -n '/^\[24\]/,/^\$/p' '$W/dall.txt' > '$W/d24.txt';
   [ \$(grep -c '^  ok' '$W/d24.txt') = 7 ] &&
   ! grep -q 'FAIL' '$W/d24.txt'"
chk reader.reads_first "reader_test: the reader reads first, and the nudge goes on through a key's wait" \
  "for f in reader reader32 \$([ $QEMU_OK = 1 ] && echo reader_arm); do
     grep -q '^  ok   another thread holding the deck lock 60 ms, each hold begun right after a step: in each of five the reader read the device at its next period' '$W/'\$f.txt &&
     grep -q '^  ok   ... each hold.s read taken within a period of its start: in the reader.s first period of the hold' '$W/'\$f.txt &&
     [ \$(sed -n '/^\[14\]/,/^PASSED/p' '$W/'\$f.txt | grep -c '^  ok   a [0-9]* ms wait at ') = 3 ] ||
     exit 1;
   done"
chk beat0.sim "the phantom first beat, in three builds" \
  "rm -rf '$W/b0' &&
   mkdir -p '$W/b0' &&
   python3 -I tests/beat0_check.py --make tests/testdata/synth_caseD.DAT '$W/b0/b0.DAT' > /dev/null &&
   for b in mdj_player player_san player32; do
     MDJ_SIM_TRACE=1 '$W/'\$b --sim /dev/null tests/testdata/sim_beat0.txt --shots '$W/b0' --track tests/testdata/synth_caseD_lame.mp3 '$W/b0/b0.DAT' tests/testdata/synth_caseD.EXT > '$W/b0/'\$b.log 2>&1 &&
     python3 -I tests/beat0_check.py '$W/b0/'\$b.log | kept | grep -qx 'PASSED: 5 checks' ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk beat0.sim_arm "the phantom first beat through the image's player" \
    "rm -rf '$W/b04' &&
     mkdir -p '$W/b04' &&
     python3 -I tests/beat0_check.py --make tests/testdata/synth_caseD.DAT '$W/b04/b0.DAT' > /dev/null &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim /dev/null tests/testdata/sim_beat0.txt --shots '$W/b04' --track tests/testdata/synth_caseD_lame.mp3 '$W/b04/b0.DAT' tests/testdata/synth_caseD.EXT > '$W/b04/log' 2>&1 &&
     python3 -I tests/beat0_check.py '$W/b04/log' | kept | grep -qx 'PASSED: 5 checks'"
else need "beat0.sim_arm: the phantom first beat through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk lockalloc.lines "the main loop's lines are said with the deck lock let go" \
  "for f in lockalloc.u lockalloc_san.u lockalloc32.u \$([ $QEMU_OK = 1 ] && echo lockalloc_arm.u); do
     [ \$(sed -n '/^\[7\]/,/^\[8\]/p' '$W/'\$f.txt | grep -c '^  ok ') = 3 ] &&
     grep -q '^  ok   ... none of them printed with the lock held (0 of ' '$W/'\$f.txt ||
     exit 1;
   done &&
   for s in sim_session sim_cues; do
     grep -q '^  ok   (test player 6g) no stdio print with the deck lock held: 0 of ' '$W/lockalloc.'\$s.txt ||
     exit 1;
   done"
chk lockalloc.pause "nothing allocated or printed under the deck lock while the CDJ's pause loops" \
  "for b in lockalloc lockalloc32; do
     '$W/'\$b --sim /dev/null tests/testdata/sim_pause.txt --shots '$W/ps' --unit 0x0d --track '$W/ps/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/'\$b.pause.txt 2> '$W/'\$b.pause.err &&
     grep -qx 'PASSED: 0 failure(s)' '$W/'\$b.pause.txt &&
     grep -q '^  ok   no allocator call under the deck lock (none)' '$W/'\$b.pause.txt &&
     grep -q '^  ok   (test player 6g) no stdio print with the deck lock held: 0 of ' '$W/'\$b.pause.txt ||
     exit 1;
   done"
cd "$ROOT"
if [ $QEMU_OK = 1 ]; then
  # needs: cost.build cost.periods_build
  chk cost.pause "the audible pause costs at most 5 % more than playing" \
    "cost_pause"
else need "cost.pause: the audible pause's cost on the ARM926 (test player 6g): qemu-arm and §9's cpu_bench_sym.armv5 and periodmax"; fi


cd player
chk aulog.tsan "aulog_test whole, race-free under ThreadSanitizer" \
  "rm -rf '$W/au6' &&
   mkdir -p '$W/au6' &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=thread -o '$W/aulog_tsanw' tests/aulog_test.c $MAD -lpthread -lm &&
   {
     SA='';
     setarch \$(uname -m) -R true 2>/dev/null &&
     SA=\"setarch \$(uname -m) -R\";
     \$SA '$W/aulog_tsanw' '$W/au6' > '$W/au_tsanw.txt' 2> '$W/au_tsanw.err';
   } &&
   grep -qx 'PASSED: 0 failure(s)' '$W/au_tsanw.txt' &&
   [ \$(grep -c '^  ok ' '$W/au_tsanw.txt') = 24 ] &&
   ! grep -q ThreadSanitizer '$W/au_tsanw.err' '$W/au_tsanw.txt'"
cd "$ROOT"

section "CUE/LOOP CALL, the loop's dip (test player 6h, FINDINGS Addendum 91)"
cd player
chk calldip.host "calldip_test, host and ASan+UBSan: CUE/LOOP CALL and the loop's dip" \
  "gcc -O2 -std=gnu11 -fwrapv -Isrc -o '$W/calldip_test' tests/calldip_test.c -lm &&
   '$W/calldip_test' > '$W/cdt.txt' &&
   grep -qx 'PASSED: 0 failure(s) (122 checks)' '$W/cdt.txt' &&
   [ \$(grep -c '^  ok' '$W/cdt.txt') = 122 ] &&
   ! grep -q 'FAIL' '$W/cdt.txt' &&
   gcc -O1 -g -std=gnu11 -fwrapv -Isrc -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/calldip_san' tests/calldip_test.c -lm &&
   ASAN_OPTIONS=detect_leaks=1 '$W/calldip_san' > '$W/cdt_san.txt' 2> '$W/cdt_san.err' &&
   cmp -s '$W/cdt.txt' '$W/cdt_san.txt' &&
   ! grep -q 'runtime error\|AddressSanitizer\|LeakSanitizer' '$W/cdt_san.err'"
chk calldip.x32 "calldip_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/calldip32' tests/calldip_test.c &&
   '$W/calldip32' > '$W/cdt32.txt' &&
   cmp -s '$W/cdt.txt' '$W/cdt32.txt'"
if [ $QEMU_OK = 1 ]; then
  chk calldip.arm "calldip_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/calldip_test.armv5' tests/calldip_test.c src/atomics_mt.c &&
     file '$W/arm/calldip_test.armv5' | grep -q 'ARM.*statically linked' &&
     qemu-arm-static '$W/arm/calldip_test.armv5' > '$W/cdt_arm.txt' &&
     cmp -s '$W/cdt.txt' '$W/cdt_arm.txt'"
else need "calldip.arm: ARMv5 calldip_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk calldip.sim "CUE/LOOP CALL and the loop's dip through the player, in three builds" \
  "rm -rf '$W/cd' &&
   mkdir -p '$W/cd' &&
   python3 -I tests/pause_check.py --make '$W/cd' > /dev/null &&
   for b in mdj_player player_san player32; do
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/cd/'\$b.raw tests/testdata/sim_calldip.txt --shots '$W/cd' --unit 0x0d --track '$W/cd/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/cd/'\$b.log 2>&1 ||
     exit 1;
     python3 -I tests/calldip_check.py '$W/cd/'\$b.log '$W/cd/'\$b.raw tests/testdata/sim_calldip.txt > '$W/cd/'\$b.chk &&
     grep -qx 'PASSED: 10 checks' '$W/cd/'\$b.chk ||
     exit 1;
   done &&
   cmp '$W/cd/mdj_player.raw' '$W/cd/player_san.raw' &&
   cmp '$W/cd/mdj_player.raw' '$W/cd/player32.raw'"
if [ $QEMU_OK = 1 ]; then
  chk calldip.sim_arm "CUE/LOOP CALL and the loop's dip through the image's player" \
    "rm -rf '$W/cd4' &&
     mkdir -p '$W/cd4' &&
     python3 -I tests/pause_check.py --make '$W/cd4' > /dev/null &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/cd4/a.raw' tests/testdata/sim_calldip.txt --shots '$W/cd4' --unit 0x0d --track '$W/cd4/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/cd4/a.log' 2>&1 &&
     python3 -I tests/calldip_check.py '$W/cd4/a.log' '$W/cd4/a.raw' tests/testdata/sim_calldip.txt | kept | grep -qx 'PASSED: 10 checks' &&
     cmp '$W/cd4/a.raw' '$W/cd/mdj_player.raw'"
else need "calldip.sim_arm: CUE/LOOP CALL and the loop-repeat dip through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk lockalloc.calls "nothing allocated or printed under the deck lock while CALL and the dip run" \
  "rm -rf '$W/la6h' &&
   mkdir -p '$W/la6h' &&
   python3 -I tests/pause_check.py --make '$W/la6h' > /dev/null &&
   for b in lockalloc lockalloc32; do
     '$W/'\$b --sim /dev/null tests/testdata/sim_calldip.txt --shots '$W/la6h' --unit 0x0d --track '$W/la6h/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/la6h/'\$b.cd.txt 2> '$W/la6h/'\$b.cd.err &&
     printf 'auto_cue=0\n' > '$W/la6h/'\$b.ac.txt &&
     '$W/'\$b --sim /dev/null tests/testdata/sim_pause_loadoff.txt --shots '$W/la6h' --unit 0x0d --settings '$W/la6h/'\$b.ac.txt --track '$W/la6h/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/la6h/'\$b.lo.txt 2> '$W/la6h/'\$b.lo.err ||
     exit 1;
     for s in cd lo; do
       grep -qx 'PASSED: 0 failure(s)' '$W/la6h/'\$b.\$s.txt &&
       grep -q '^  ok   no allocator call under the deck lock (none)' '$W/la6h/'\$b.\$s.txt &&
       grep -q '^  ok   (test player 6g) no stdio print with the deck lock held: 0 of ' '$W/la6h/'\$b.\$s.txt ||
       exit 1;
     done;
   done"
cd "$ROOT"
if [ $QEMU_OK = 1 ]; then
  # needs: cost.build cost.periods_build
  chk cost.loop_dip "the loop's dip costs at most 2 % more than its hard join" \
    "cost_loop_dip"
else need "cost.loop_dip: the loop-repeat dip's cost on the ARM926 (test player 6h): qemu-arm and §9's cpu_bench_sym.armv5 and periodmax"; fi
chk gate.no_sanitizer_options "no sanitizer option of the caller's reaches a check" \
  "awk '{l=\$0; sub(/#.*/,\"\",l)} l~/(^|; )unset ASAN_OPTIONS UBSAN_OPTIONS TSAN_OPTIONS LSAN_OPTIONS MSAN_OPTIONS( |\$)/{if(!u)u=NR} /^chk /{if(!c)c=NR} END{exit !(u&&c&&u<c)}' '$ROOT/verify.sh' &&
   [ -z \"\${ASAN_OPTIONS+x}\${UBSAN_OPTIONS+x}\${TSAN_OPTIONS+x}\${LSAN_OPTIONS+x}\${MSAN_OPTIONS+x}\" ]"
if [ $QEMU_OK = 1 ]; then
  # needs: cost.build cost.periods_build
  chk cost.halving "a halving's jump costs its period at most 20,000 more" \
    "cost_halving"
else need "cost.halving: a halving's jump on the ARM926 (6h's check): qemu-arm and §9's cpu_bench_sym.armv5 and periodmax"; fi

section "a loop halved with QUANTIZE on (releases A61 and A65, FINDINGS Addenda 92 and 107)"
cd player
chk halving.sim "a loop halved with QUANTIZE on plays its beat out, through the player, in three builds" \
  "rm -rf '$W/hq' &&
   mkdir -p '$W/hq' &&
   python3 -I tests/pause_check.py --make '$W/hq' > /dev/null &&
   for b in mdj_player player_san player32; do
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/hq/'\$b.raw tests/testdata/sim_halveq.txt --shots '$W/hq' --unit 0x0d --track '$W/hq/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/hq/'\$b.log 2>&1 ||
     exit 1;
     python3 -I tests/calldip_check.py --halved '$W/hq/'\$b.log '$W/hq/'\$b.raw tests/testdata/sim_halveq.txt > '$W/hq/'\$b.chk &&
     grep -qx 'PASSED: 3 checks' '$W/hq/'\$b.chk &&
     [ \$(grep -c '^  ok ' '$W/hq/'\$b.chk) = 3 ] ||
     exit 1;
   done &&
   cmp '$W/hq/mdj_player.raw' '$W/hq/player_san.raw' &&
   cmp '$W/hq/mdj_player.raw' '$W/hq/player32.raw'"
if [ $QEMU_OK = 1 ]; then
  chk halving.sim_arm "a loop halved with QUANTIZE on plays its beat out, through the image's player" \
    "rm -rf '$W/hq4' &&
     mkdir -p '$W/hq4' &&
     python3 -I tests/pause_check.py --make '$W/hq4' > /dev/null &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/hq4/a.raw' tests/testdata/sim_halveq.txt --shots '$W/hq4' --unit 0x0d --track '$W/hq4/p44.wav' tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT > '$W/hq4/a.log' 2>&1 &&
     python3 -I tests/calldip_check.py --halved '$W/hq4/a.log' '$W/hq4/a.raw' tests/testdata/sim_halveq.txt | kept | grep -qx 'PASSED: 3 checks' &&
     cmp '$W/hq4/a.raw' '$W/hq/mdj_player.raw'"
else need "halving.sim_arm: a loop halved with QUANTIZE on and a beat grid through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
cd "$ROOT"
if [ $QEMU_OK = 1 ]; then
  # needs: cost.build cost.periods_build
  chk cost.halving_in_phase "landing in phase costs the jump's period at most 1,000 more" \
    "cost_halving_in_phase"
else need "cost.halving_in_phase: the in-phase landing of a halving's jump on the ARM926 (release A61): qemu-arm and §9's cpu_bench_sym.armv5 and periodmax"; fi

section "the source buttons, the LINK source (test player 6i, FINDINGS Addendum 96)"
cd player
chk synth_stick.host "the synthetic stick: its export read by two readers" \
  "rm -rf '$W/syn6i' &&
   python3 -I tests/synth_stick.py '$W/syn6i' &&
   gcc -O2 -std=gnu11 -Isrc -o '$W/lib_test6i' tests/lib_test.c &&
   '$W/lib_test6i' '$W/syn6i/PIONEER/rekordbox/export.pdb' --dump > '$W/syn6i.txt' &&
   head -1 '$W/syn6i.txt' | grep -q '^lib: 12 tracks, 2 artists, 1 albums, 2 keys, 4 playlists, 10 entries, 0 artwork rows' &&
   [ \$(grep -c '^T ' '$W/syn6i.txt') = 12 ] &&
   [ \$(grep -c '^P ' '$W/syn6i.txt') = 4 ] &&
   [ \$(grep -c '^E ' '$W/syn6i.txt') = 10 ] &&
   for r in \$(grep '^T ' '$W/syn6i.txt' | cut -d'|' -f6,7 | tr '|' ' '); do
     [ -s '$W/syn6i'\$r ] ||
     exit 1;
   done"
chk source_buttons.sim "the source buttons and the browser's levels on the MDJ-900" \
  "for b in mdj_player player_san player32; do
     p=27471;
     [ \$b = player_san ] &&
     p=27472;
     [ \$b = player32 ] &&
     p=27473;
     rm -rf '$W/src6i' &&
     mkdir -p '$W/src6i/sh' &&
     python3 -I tests/synth_stick.py '$W/src6i/own' --keymap 'PLAY=B2:2\\r\\nCUE=B0:8\\r\\nBROWSE_PUSH=B1:531\\r\\nBACK=B1:1308\\r\\nDIR_REVERSE=B0:815\\r\\nMENU=B1:2336\\r\\n' &&
     python3 -I tests/synth_stick.py '$W/src6i/peer' &&
     python3 -I tests/synth_stick.py '$W/src6i/kmo' --keymap-only 'PLAY=B1:1580\\r\\n' &&
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/src6i/a.raw' tests/testdata/sim_source.txt --shots '$W/src6i/sh' --unit 0x0d --stick '$W/src6i/own' --link-serve '$W/src6i/peer' \$p --link-peer \$p > '$W/src6i/log' 2>&1 &&
     python3 -I tests/source_check.py '$W/src6i/log' '$W/src6i/sh' > '$W/src6i/check.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6i/check.txt' &&
     [ \$(grep -c '^  ok' '$W/src6i/check.txt') = 12 ] &&
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/src6i/b.raw' tests/testdata/sim_source_nolib.txt --shots '$W/src6i/sh' --unit 0x0d --stick '$W/src6i/kmo' --link-serve '$W/src6i/peer' \$((p+10)) --link-peer \$((p+10)) > '$W/src6i/logb' 2>&1 &&
     python3 -I tests/source_check.py --nolib '$W/src6i/logb' '$W/src6i/sh' > '$W/src6i/checkb.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6i/checkb.txt' &&
     [ \$(grep -c '^  ok' '$W/src6i/checkb.txt') = 5 ] &&
     MDJ_SIM_TRACE=1 '$W/'\$b --sim '$W/src6i/c.raw' tests/testdata/sim_source_nolib.txt --shots '$W/src6i/sh' --unit 0x0d --stick '$W/src6i/none' --link-serve '$W/src6i/peer' \$((p+20)) --link-peer \$((p+20)) > '$W/src6i/logc' 2>&1 &&
     python3 -I tests/source_check.py --nostick '$W/src6i/logc' '$W/src6i/sh' > '$W/src6i/checkc.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6i/checkc.txt' &&
     [ \$(grep -c '^  ok' '$W/src6i/checkc.txt') = 5 ] ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk source_buttons.sim_arm "the source buttons through the image's player" \
    "rm -rf '$W/src6a' &&
     mkdir -p '$W/src6a/sh' &&
     python3 -I tests/synth_stick.py '$W/src6a/own' --keymap 'PLAY=B2:2\\r\\nCUE=B0:8\\r\\nBROWSE_PUSH=B1:531\\r\\nBACK=B1:1308\\r\\nDIR_REVERSE=B0:815\\r\\nMENU=B1:2336\\r\\n' &&
     python3 -I tests/synth_stick.py '$W/src6a/peer' &&
     python3 -I tests/synth_stick.py '$W/src6a/kmo' --keymap-only 'PLAY=B1:1580\\r\\n' &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/src6a/a.raw' tests/testdata/sim_source.txt --shots '$W/src6a/sh' --unit 0x0d --stick '$W/src6a/own' --link-serve '$W/src6a/peer' 27474 --link-peer 27474 > '$W/src6a/log' 2>&1 &&
     python3 -I tests/source_check.py '$W/src6a/log' '$W/src6a/sh' > '$W/src6a/check.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6a/check.txt' &&
     [ \$(grep -c '^  ok' '$W/src6a/check.txt') = 12 ] &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/src6a/b.raw' tests/testdata/sim_source_nolib.txt --shots '$W/src6a/sh' --unit 0x0d --stick '$W/src6a/kmo' --link-serve '$W/src6a/peer' 27484 --link-peer 27484 > '$W/src6a/logb' 2>&1 &&
     python3 -I tests/source_check.py --nolib '$W/src6a/logb' '$W/src6a/sh' > '$W/src6a/checkb.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6a/checkb.txt' &&
     [ \$(grep -c '^  ok' '$W/src6a/checkb.txt') = 5 ] &&
     MDJ_SIM_TRACE=1 qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/src6a/c.raw' tests/testdata/sim_source_nolib.txt --shots '$W/src6a/sh' --unit 0x0d --stick '$W/src6a/none' --link-serve '$W/src6a/peer' 27494 --link-peer 27494 > '$W/src6a/logc' 2>&1 &&
     python3 -I tests/source_check.py --nostick '$W/src6a/logc' '$W/src6a/sh' > '$W/src6a/checkc.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/src6a/checkc.txt' &&
     [ \$(grep -c '^  ok' '$W/src6a/checkc.txt') = 5 ]"
else need "source_buttons.sim_arm: the source buttons through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk linkhold.host "linkhold_test, host and ASan+UBSan: the LINK source through silences and loss" \
  "rm -rf '$W/lh6i' '$W/lho6i' &&
   mkdir -p '$W/lh6i/h' '$W/lh6i/s' '$W/lho6i' &&
   python3 -I tests/synth_stick.py '$W/lh6i/stick' --long 240 &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linkhold' tests/linkhold_test.c $MAD -lpthread -lm &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/lho6i/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/linkhold_san' tests/linkhold_test.c '$W/lho6i/'*.o -lpthread -lm &&
   '$W/linkhold' '$W/lh6i/stick' '$W/lh6i/h' > '$W/lh6i/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lh6i/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/lh6i/h.txt') = 31 ] &&
   '$W/linkhold_san' '$W/lh6i/stick' '$W/lh6i/s' > '$W/lh6i/s.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lh6i/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/lh6i/s.txt') = 31 ]"
chk linkhold.x32 "linkhold_test as a 32-bit binary" \
  "rm -rf '$W/lh6i/x' &&
   mkdir -p '$W/lh6i/x' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linkhold32' tests/linkhold_test.c $MAD &&
   '$W/linkhold32' '$W/lh6i/stick' '$W/lh6i/x' > '$W/lh6i/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lh6i/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/lh6i/x.txt') = 31 ]"
if [ $QEMU_OK = 1 ]; then
  chk linkhold.arm "linkhold_test as compiled for the unit" \
    "rm -rf '$W/lh6i/a' &&
     mkdir -p '$W/lh6i/a' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/linkhold.armv5' tests/linkhold_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/linkhold.armv5' '$W/lh6i/stick' '$W/lh6i/a' > '$W/lh6i/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lh6i/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/lh6i/a.txt') = 31 ]"
else need "linkhold.arm: ARMv5 linkhold_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk linkhold.tsan "linkhold_test, race-free under ThreadSanitizer" \
  "rm -rf '$W/lh6i/t' &&
   mkdir -p '$W/lh6i/t' &&
   gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linkhold_tsan' tests/linkhold_test.c $MAD -lpthread -lm &&
   setarch \$(uname -m) -R '$W/linkhold_tsan' '$W/lh6i/stick' '$W/lh6i/t' > '$W/lh6i/t.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lh6i/t.txt' &&
   [ \$(grep -c '^  ok ' '$W/lh6i/t.txt') = 31 ] &&
   ! grep -q 'ThreadSanitizer' '$W/lh6i/t.txt' '$W/lh6i/t/linkhold.log'"
section "a track's load off the main loop, the sync's measurement (test player 6k, FINDINGS Addendum 98)"
chk loadoff.host "loadoff_test, host and ASan+UBSan: a track's load off the main loop" \
  "rm -rf '$W/lo6k' '$W/loo6k' &&
   mkdir -p '$W/lo6k/h' '$W/lo6k/s' '$W/loo6k' &&
   python3 -I tests/synth_stick.py '$W/lo6k/stick' --long 120 &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/loadoff' tests/loadoff_test.c $MAD -lpthread -lm &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/loo6k/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/loadoff_san' tests/loadoff_test.c '$W/loo6k/'*.o -lpthread -lm &&
   '$W/loadoff' '$W/lo6k/stick' '$W/lo6k/h' > '$W/lo6k/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lo6k/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/lo6k/h.txt') = 80 ] &&
   '$W/loadoff_san' '$W/lo6k/stick' '$W/lo6k/s' > '$W/lo6k/s.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lo6k/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/lo6k/s.txt') = 80 ]"
chk loadoff.x32 "loadoff_test as a 32-bit binary" \
  "rm -rf '$W/lo6k/x' &&
   mkdir -p '$W/lo6k/x' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/loadoff32' tests/loadoff_test.c $MAD &&
   '$W/loadoff32' '$W/lo6k/stick' '$W/lo6k/x' > '$W/lo6k/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lo6k/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/lo6k/x.txt') = 80 ]"
if [ $QEMU_OK = 1 ]; then
  chk loadoff.arm "loadoff_test as compiled for the unit" \
    "rm -rf '$W/lo6k/a' &&
     mkdir -p '$W/lo6k/a' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/loadoff.armv5' tests/loadoff_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/loadoff.armv5' '$W/lo6k/stick' '$W/lo6k/a' > '$W/lo6k/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lo6k/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/lo6k/a.txt') = 80 ]"
else need "loadoff.arm: ARMv5 loadoff_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk loadoff.tsan "loadoff_test, race-free under ThreadSanitizer" \
  "rm -rf '$W/lo6k/t' &&
   mkdir -p '$W/lo6k/t' &&
   gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/loadoff_tsan' tests/loadoff_test.c $MAD -lpthread -lm &&
   setarch \$(uname -m) -R '$W/loadoff_tsan' '$W/lo6k/stick' '$W/lo6k/t' > '$W/lo6k/t.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lo6k/t.txt' &&
   [ \$(grep -c '^  ok ' '$W/lo6k/t.txt') = 80 ] &&
   ! grep -q 'ThreadSanitizer' '$W/lo6k/t.txt' '$W/lo6k/t/loadoff.log'"
chk syncsum.sim "the sync's measurement line" \
  "for b in mdj_player player_san player32; do
     rm -rf '$W/ss6k' &&
     mkdir -p '$W/ss6k/sh' &&
     python3 -I tests/synth_stick.py '$W/ss6k/stick' --tracks 9 --long 40 &&
     '$W/'\$b --sim '$W/ss6k/a.raw' tests/testdata/sim_syncsum.txt --shots '$W/ss6k/sh' --stick '$W/ss6k/stick' > '$W/ss6k/log' 2>&1 &&
     python3 -I tests/syncsum_check.py '$W/ss6k/log' > '$W/ss6k/check.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/ss6k/check.txt' &&
     [ \$(grep -c '^  ok' '$W/ss6k/check.txt') = 6 ] ||
     exit 1;
   done"
if [ $QEMU_OK = 1 ]; then
  chk syncsum.sim_arm "the sync's measurement line through the image's player" \
    "rm -rf '$W/ss6a' &&
     mkdir -p '$W/ss6a/sh' &&
     python3 -I tests/synth_stick.py '$W/ss6a/stick' --tracks 9 --long 40 &&
     qemu-arm-static '$W/arm/mdj_player.armv5' --sim '$W/ss6a/a.raw' tests/testdata/sim_syncsum.txt --shots '$W/ss6a/sh' --stick '$W/ss6a/stick' > '$W/ss6a/log' 2>&1 &&
     python3 -I tests/syncsum_check.py '$W/ss6a/log' > '$W/ss6a/check.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/ss6a/check.txt' &&
     [ \$(grep -c '^  ok' '$W/ss6a/check.txt') = 6 ]"
else need "syncsum.sim_arm: the sync's measurement line through the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
section "the library's memory and speed, one way to run a job (release A63, FINDINGS Addendum 99)"
chk libram.host "libram_test, host and ASan+UBSan: the library's load takes no heap block but its arrays" \
  "rm -rf '$W/lr63' &&
   mkdir -p '$W/lr63' &&
   python3 -I tests/bigpdb.py '$W/lr63/lr.pdb' 600 40 30 &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/libram' tests/libram_test.c &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/libram_san' tests/libram_test.c &&
   '$W/libram' '$W/lr63/lr.pdb' > '$W/lr63/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lr63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/lr63/h.txt') = 14 ] &&
   '$W/libram_san' '$W/lr63/lr.pdb' > '$W/lr63/s.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lr63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/lr63/s.txt') = 14 ]"
chk libram.x32 "libram_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/libram32' tests/libram_test.c &&
   '$W/libram32' '$W/lr63/lr.pdb' > '$W/lr63/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lr63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/lr63/x.txt') = 14 ]"
if [ $QEMU_OK = 1 ]; then
  chk libram.arm "libram_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/libram.armv5' tests/libram_test.c src/atomics_mt.c &&
     qemu-arm-static '$W/arm/libram.armv5' '$W/lr63/lr.pdb' > '$W/lr63/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lr63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/lr63/a.txt') = 14 ]"
else need "libram.arm: ARMv5 libram_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk mp3alloc.host "mp3alloc_test, host and ASan+UBSan: an MP3 opened with an allocation refused" \
  "rm -rf '$W/ma63' '$W/mao63' &&
   mkdir -p '$W/ma63' '$W/mao63' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mp3alloc' tests/mp3alloc_test.c $MAD -lpthread -lm &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/mao63/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/mp3alloc_san' tests/mp3alloc_test.c '$W/mao63/'*.o -lpthread -lm &&
   '$W/mp3alloc' tests/testdata > '$W/ma63/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ma63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/ma63/h.txt') = 5 ] &&
   '$W/mp3alloc_san' tests/testdata > '$W/ma63/s.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ma63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/ma63/s.txt') = 5 ]"
chk mp3alloc.x32 "mp3alloc_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/mp3alloc32' tests/mp3alloc_test.c $MAD &&
   '$W/mp3alloc32' tests/testdata > '$W/ma63/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ma63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/ma63/x.txt') = 5 ]"
if [ $QEMU_OK = 1 ]; then
  chk mp3alloc.arm "mp3alloc_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/mp3alloc.armv5' tests/mp3alloc_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/mp3alloc.armv5' tests/testdata > '$W/ma63/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/ma63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/ma63/a.txt') = 5 ]"
else need "mp3alloc.arm: ARMv5 mp3alloc_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk job.host "job_test, host and ASan+UBSan: one way to run work beside the main loop" \
  "rm -rf '$W/jt63' &&
   mkdir -p '$W/jt63' &&
   gcc -O2 -std=gnu11 -fwrapv -Isrc -o '$W/job' tests/job_test.c -lpthread &&
   gcc -O1 -g -std=gnu11 -fwrapv -Isrc -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/job_san' tests/job_test.c -lpthread &&
   '$W/job' > '$W/jt63/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jt63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/jt63/h.txt') = 4 ] &&
   '$W/job_san' > '$W/jt63/s.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jt63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/jt63/s.txt') = 4 ]"
chk job.x32 "job_test as a 32-bit binary" \
  "$X32 -Isrc -o '$W/job32' tests/job_test.c &&
   '$W/job32' > '$W/jt63/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jt63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/jt63/x.txt') = 4 ]"
if [ $QEMU_OK = 1 ]; then
  chk job.arm "job_test as compiled for the unit" \
    "$ARM -Isrc -o '$W/arm/job.armv5' tests/job_test.c src/atomics_mt.c -lpthread &&
     qemu-arm-static '$W/arm/job.armv5' > '$W/jt63/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/jt63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/jt63/a.txt') = 4 ]"
else need "job.arm: ARMv5 job_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk job.tsan "job_test, race-free under ThreadSanitizer" \
  "rm -rf '$W/jt63/t' &&
   mkdir -p '$W/jt63/t' &&
   gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -Isrc -o '$W/job_tsan' tests/job_test.c -lpthread &&
   setarch \$(uname -m) -R '$W/job_tsan' > '$W/jt63/t.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/jt63/t.txt' &&
   [ \$(grep -c '^  ok ' '$W/jt63/t.txt') = 4 ] &&
   ! grep -q 'ThreadSanitizer' '$W/jt63/t.txt'"
chk source.audio_stop "the audio thread's stop check is a plain load" \
  "words 14"
chk linkreply.host "linkreply_test, host and ASan+UBSan: the file service answers in one piece" \
  "rm -rf '$W/lk63' &&
   mkdir -p '$W/lk63/h' '$W/lk63/s' &&
   gcc -O2 -std=gnu11 -fwrapv -Isrc -o '$W/linkreply' tests/linkreply_test.c -lpthread &&
   gcc -O1 -g -std=gnu11 -fwrapv -Isrc -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/linkreply_san' tests/linkreply_test.c -lpthread &&
   '$W/linkreply' '$W/lk63/h' 27241 > '$W/lk63/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lk63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/lk63/h.txt') = 17 ] &&
   '$W/linkreply_san' '$W/lk63/s' 27242 > '$W/lk63/s.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lk63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/lk63/s.txt') = 17 ]"
sed -n 's/^  (\(.*\))$/        host: \1/p' "$W/lk63/h.txt" 2>/dev/null
chk linkreply.x32 "linkreply_test as a 32-bit binary" \
  "mkdir -p '$W/lk63/x' &&
   $X32 -Isrc -o '$W/linkreply32' tests/linkreply_test.c &&
   '$W/linkreply32' '$W/lk63/x' 27243 > '$W/lk63/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lk63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/lk63/x.txt') = 17 ]"
if [ $QEMU_OK = 1 ]; then
  chk linkreply.arm "linkreply_test as compiled for the unit" \
    "mkdir -p '$W/lk63/a' &&
     $ARM -Isrc -o '$W/arm/linkreply.armv5' tests/linkreply_test.c src/atomics_mt.c -lpthread &&
     qemu-arm-static '$W/arm/linkreply.armv5' '$W/lk63/a' 27244 > '$W/lk63/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/lk63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/lk63/a.txt') = 17 ]"
else need "linkreply.arm: ARMv5 linkreply_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk linkreply.tsan "linkreply_test, race-free under ThreadSanitizer" \
  "mkdir -p '$W/lk63/t' &&
   gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -Isrc -o '$W/linkreply_tsan' tests/linkreply_test.c -lpthread &&
   setarch \$(uname -m) -R '$W/linkreply_tsan' '$W/lk63/t' 27245 > '$W/lk63/t.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/lk63/t.txt' &&
   [ \$(grep -c '^  ok ' '$W/lk63/t.txt') = 17 ] &&
   ! grep -q 'ThreadSanitizer' '$W/lk63/t.txt'"
chk linksort.host "linksort_test, host and ASan+UBSan: the other player's library sorted off the main loop" \
  "rm -rf '$W/ls63' '$W/lso63' &&
   mkdir -p '$W/ls63/stick/PIONEER/rekordbox' '$W/lso63' &&
   python3 -I tests/bigpdb.py '$W/ls63/stick/PIONEER/rekordbox/export.pdb' 4000 50 80 &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linksort' tests/linksort_test.c $MAD -lpthread -lm &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/lso63/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/linksort_san' tests/linksort_test.c '$W/lso63/'*.o -lpthread -lm &&
   '$W/linksort' '$W/ls63/stick' 27246 > '$W/ls63/h.txt' 2>'$W/ls63/h.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ls63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/ls63/h.txt') = 2 ] &&
   '$W/linksort_san' '$W/ls63/stick' 27247 > '$W/ls63/s.txt' 2>'$W/ls63/s.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ls63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/ls63/s.txt') = 2 ]"
chk linksort.x32 "linksort_test as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linksort32' tests/linksort_test.c $MAD &&
   '$W/linksort32' '$W/ls63/stick' 27248 > '$W/ls63/x.txt' 2>'$W/ls63/x.err' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ls63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/ls63/x.txt') = 2 ]"
if [ $QEMU_OK = 1 ]; then
  chk linksort.arm "linksort_test as compiled for the unit" \
    "$ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/linksort.armv5' tests/linksort_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/linksort.armv5' '$W/ls63/stick' 27249 > '$W/ls63/a.txt' 2>'$W/ls63/a.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/ls63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/ls63/a.txt') = 2 ]"
else need "linksort.arm: ARMv5 linksort_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk linksort.tsan "linksort_test, race-free under ThreadSanitizer" \
  "gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/linksort_tsan' tests/linksort_test.c $MAD -lpthread -lm &&
   setarch \$(uname -m) -R '$W/linksort_tsan' '$W/ls63/stick' 27250 > '$W/ls63/t.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/ls63/t.txt' &&
   [ \$(grep -c '^  ok ' '$W/ls63/t.txt') = 2 ] &&
   ! grep -q 'ThreadSanitizer' '$W/ls63/t.txt'"
if [ $QEMU_OK = 1 ]; then
  chk cost.library_build "the library's bench builds for ARMv5, with its synthetic exports" \
    "$ARM -g -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/brbench_sym.armv5' bench/brbench.c $MAD src/atomics_mt.c -lpthread -lm &&
     python3 -I tests/bigpdb.py '$W/big4000.pdb' 4000 50 80 &&
     python3 -I tests/bigpdb.py '$W/bignames.pdb' 4000 50 80 --names &&
     python3 -I tests/bigpdb.py '$W/bigpl.pdb' 4000 256 64 &&
     python3 -I tests/bigpdb.py '$W/big1.pdb' 1 0 0"
  # needs: cost.library_build
  chk cost.library_sort "the sort of 4,000 tracks by title costs 5 to 30 M" \
    "cost_library_sort"
  # needs: cost.library_build
  chk cost.library_load "the load of 4,000 tracks, 2,000 artists and 2,000 albums costs 20 to 70 M" \
    "cost_library_load"
  # needs: cost.library_build
  chk cost.playlist_frame "the playlist list's frame at the parser's caps costs 0.1 to 1.0 M" \
    "cost_playlist_frame"
  # needs: cost.library_build
  chk cost.browser_frame "the browser's frame over 4,000 tracks costs 0.1 to 0.7 M" \
    "cost_browser_frame"
else need "cost.library_build to cost.browser_frame (5 checks): the library's and the browser's costs on the ARM926 (release A63's second step): qemu-arm and brbench"; fi
section "the player's files and their folders (release A65, FINDINGS Addendum 108)"
chk source.folders "the player's files lie in their folders, common/ takes nothing from dj/, and each part of the program is included once" \
  "python3 -I -B tests/files_check.py > '$W/files.txt' &&
   says '$W/files.txt' 'FILES RIGHT: 28 in common, 71 in dj; the program'\''s parts: app_load (app_save app_loadjob app_loader app_walk) app_sync (app_pads app_beatsync app_prolink app_simcdj app_beatpost app_syncstep app_keys) app_audio (app_auout app_auperiod) app_screen (app_cover app_report app_draw) app_link app_input app_stick app_sim (app_simrun app_simevent)'"
chk folders.self "a file, a folder, an include or a part of the program in the wrong place is told" \
  "python3 -I -B tests/files_check.py --selftest '$W/files' > '$W/files_self.txt' &&
   says '$W/files_self.txt' 'FILES SELFTEST PASSED: 15 of 15'"
section "lengths no file should have, nothing left outside a run's folder (release A63, FINDINGS Addendum 99)"
chk badlen.host "badlen_test, host and ASan+UBSan: a length no file should have holds no load up" \
  "rm -rf '$W/bl63' '$W/blo63' &&
   mkdir -p '$W/bl63/h' '$W/bl63/s' '$W/blo63' &&
   python3 -I tests/bigpdb.py '$W/bl63/l.pdb' 60 6 8 &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/badlen' tests/badlen_test.c $MAD -lpthread -lm &&
   for f in $MAD; do
     gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c \$f -o '$W/blo63/'\$(basename \$f .c).o ||
     exit 1;
   done &&
   gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=all -o '$W/badlen_san' tests/badlen_test.c '$W/blo63/'*.o -lpthread -lm &&
   '$W/badlen' '$W/bl63/h' tests/testdata '$W/bl63/l.pdb' > '$W/bl63/h.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/bl63/h.txt' &&
   [ \$(grep -c '^  ok ' '$W/bl63/h.txt') = 15 ] &&
   '$W/badlen_san' '$W/bl63/s' tests/testdata '$W/bl63/l.pdb' > '$W/bl63/s.txt' 2>&1 &&
   grep -qx 'PASSED: 0 failure(s)' '$W/bl63/s.txt' &&
   [ \$(grep -c '^  ok ' '$W/bl63/s.txt') = 15 ]"
chk badlen.x32 "badlen_test as a 32-bit binary" \
  "mkdir -p '$W/bl63/x' &&
   $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/badlen32' tests/badlen_test.c $MAD &&
   '$W/badlen32' '$W/bl63/x' tests/testdata '$W/bl63/l.pdb' > '$W/bl63/x.txt' &&
   grep -qx 'PASSED: 0 failure(s)' '$W/bl63/x.txt' &&
   [ \$(grep -c '^  ok ' '$W/bl63/x.txt') = 15 ]"
if [ $QEMU_OK = 1 ]; then
  chk badlen.arm "badlen_test as compiled for the unit" \
    "mkdir -p '$W/bl63/a' &&
     $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/arm/badlen.armv5' tests/badlen_test.c $MAD src/atomics_mt.c -lpthread -lm &&
     qemu-arm-static '$W/arm/badlen.armv5' '$W/bl63/a' tests/testdata '$W/bl63/l.pdb' > '$W/bl63/a.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/bl63/a.txt' &&
     [ \$(grep -c '^  ok ' '$W/bl63/a.txt') = 15 ]"
else need "badlen.arm: ARMv5 badlen_test (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk src.lengths_x32 "the audio readers' fuzz with lengths near 2^31 and 2^32, as a 32-bit binary" \
  "$X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/src_fuzz32' tests/src_fuzz.c $MAD &&
   TMPDIR='$W' '$W/src_fuzz32' --lengths tests/testdata/synth_src.wav tests/testdata/synth_src.flac tests/testdata/synth_src24.aiff tests/testdata/synth_caseA.mp3 tests/testdata/synth_caseD_lame.mp3 500 > '$W/src_fuzz32.txt' &&
   grep -qx 'SRC FUZZ OK' '$W/src_fuzz32.txt' &&
   [ \$(grep -c 'lengths near 2^31 and 2^32, no crash, each file' '$W/src_fuzz32.txt') = 5 ]"
chk src.lengths_asan "the same lengths under ASan+UBSan" \
  "gcc -O1 -g -std=gnu11 -fwrapv -DNDEBUG -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/src_fuzz_len' tests/src_fuzz.c '$W/blo63/'*.o -lm &&
   TMPDIR='$W' ASAN_OPTIONS=detect_leaks=0 '$W/src_fuzz_len' --lengths tests/testdata/synth_src.wav tests/testdata/synth_src.flac tests/testdata/synth_src24.aiff tests/testdata/synth_caseA.mp3 tests/testdata/synth_caseD_lame.mp3 60 > '$W/src_fuzz_len.txt' &&
   grep -qx 'SRC FUZZ OK' '$W/src_fuzz_len.txt' &&
   [ \$(grep -c 'lengths near 2^31 and 2^32, no crash, each file' '$W/src_fuzz_len.txt') = 5 ]"
chk private.no_leftovers "nothing read from the private export is left outside a run's own folder" \
  "rm -rf '$W/nw63' &&
   mkdir -p '$W/nw63/u' '$W/nw63/f' &&
   NP='$W/syn6i/PIONEER/rekordbox/export.pdb' &&
   nowrite tests/pdb_read.py \"\$NP\" > '$W/nw63/r.txt' &&
   ! nowrite tests/pdb_read.py \"\$NP\" --json '$W/nw63/no.json' > /dev/null 2> '$W/nw63/no.txt' &&
   grep -q '^nowrite: it opens a file to write' '$W/nw63/no.txt' &&
   [ ! -e '$W/nw63/no.json' ] &&
   python3 -I tests/pdb_read.py \"\$NP\" --json '$W/nw63/yes.json' > '$W/nw63/y.txt' &&
   [ -s '$W/nw63/yes.json' ] &&
   cmp -s '$W/nw63/r.txt' '$W/nw63/y.txt' &&
   printf '%s\\n' '#include <stdio.h>' '#include <stdlib.h>' '#include <string.h>' 'static FILE*nw_fopen(const char*p,const char*m){ const char*d=getenv(\"NW_DIR\"); if(strpbrk(m,\"wa+\")&&(!d||strncmp(p,d,strlen(d)))){ fprintf(stderr,\"it writes outside the folder of the run: %s\\n\",p); exit(97); } return fopen(p,m); }' '#define fopen nw_fopen' > '$W/nw63/nw.h' &&
   for t in ui_test parser_fuzz; do
     gcc -O2 -w -std=gnu11 -include '$W/nw63/nw.h' -Isrc -o '$W/nw63/'\$t tests/\$t.c ||
     exit 1;
   done &&
   NW_DIR='$W/nw63/u' '$W/nw63/ui_test' tests/testdata/synth_caseD.EXT tests/testdata/synth_caseD.DAT \"\$NP\" '$W/nw63/u/deck.ppm' '$W/nw63/u/browse.ppm' > '$W/nw63/u.txt' &&
   [ \"\$(LC_ALL=C ls '$W/nw63/u' | tr '\\n' ' ')\" = 'browse.ppm browse_playlist.ppm browse_playlists.ppm deck.ppm ' ] &&
   NW_DIR='$W/nw63/f' TMPDIR='$W/nw63/f' '$W/nw63/parser_fuzz' tests/testdata/synth_caseD.EXT tests/testdata/synth_caseD.DAT \"\$NP\" 50 > '$W/nw63/f.txt' &&
   [ -z \"\$(ls -A '$W/nw63/f')\" ] &&
   ! grep -nE '\"/tmp/[^\"]*\"' tests/*.c tests/*.h bench/*.c | grep -v 'XXXXXX\"' | grep -q . &&
   ! grep -nE 'open\\([^)]*./tmp/' tests/*.py gen/*.py | grep -v '^tests/syscall_audit.py:' | grep -q ."
chk private.fixed_names "no test gives a file in /tmp or /var/tmp a fixed name" \
  "python3 -I -B ../tools/gate_private.py --fixed-names > '$W/fixed_names.txt' 2>&1 &&
   says '$W/fixed_names.txt' 'FIXED NAMES NONE: 4 allowed, each with its reason'"
section "release A64, the screens (FINDINGS Addendum 103; DECISIONS W65)"
screens() {   # WHAT PLAYER NAME COUNT: tests/screens.py's check or faults with that player, in a folder of its own; COUNT results, every one "ok"
  local out="$W/screens_$3.txt" right
  python3 -I -B tests/screens.py "$1" --player "$2" --run "$W/screens_$3" > "$out" || { tail -5 "$out"; return 1; }
  right=$(grep -c '^  ok ' "$out")
  [ "$right" = "$4" ] || { echo "$right results, not $4: a screen or a fault came or went ($out)"; return 1; }
}
chk screens.pc "the 51 screens of the picture book are the approved ones, pixel for pixel, and what can be read on them is what the player knew" \
  "screens check '$W/mdj_player' pc 103"
chk screens.x32 "the same from the 32-bit player" \
  "screens check '$W/player32' x32 103"
if [ $QEMU_OK = 1 ]; then
  chk screens.arm "the same from the ARMv5 player that goes into the images, under qemu-arm" \
    "screens check 'qemu-arm-static $W/arm/mdj_player.armv5' arm 103"
else need "screens.arm: the screens from the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk screens.faults "the test tested: 29 faults painted into finished pictures, each found by the picture, and by the second look where it changes a value" \
  "screens faults '$W/mdj_player' faults 35"
section "release A64: the player against damaged files (FINDINGS Addendum 102)"
# san64 OUT TEST.c: that test under ASan+UBSan, libmad's objects built once
san64() {
  [ -s "$W/a64o/version.o" ] || {
    mkdir -p "$W/a64o" &&
      for f in $MAD; do
        gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c "$f" -o "$W/a64o/$(basename "$f" .c).o" || return 1
      done
  }
  gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -o "$1" "$2" "$W/a64o/"*.o -lpthread -lm
}
# rd64 PROGRAM...: readers_test over its inputs (made in $W/rd64 the first time), its digests held to the pinned ones. run64 OUT N PROGRAM...: a test run, what it says in OUT: it passed with N checks, it ended with 0 (a sanitizer that found a race or a leak ends it with another), and no sanitizer reported anything, there or in a log that the test keeps in OUT's folder. ok64 OUT N: what is in OUT alone, for a check that has looked at how its test ended itself
rd64() {
  local d="$W/rd64"
  [ -s "$d/stick.pdb" ] || {
    rm -rf "$d"
    mkdir -p "$d"
    "$@" --make "$d" &&
      python3 -I tests/bigpdb.py "$d/small.pdb" 300 20 30 > /dev/null &&
      python3 -I tests/synth_stick.py "$d/s" > /dev/null &&
      cp "$d/s/PIONEER/rekordbox/export.pdb" "$d/stick.pdb" || return 1
  }
  TMPDIR="$d" "$@" 200 tests/testdata/synth_src.wav tests/testdata/synth_src24.aiff tests/testdata/synth_src.flac tests/testdata/synth_src48.flac \
    tests/testdata/synth_caseA.mp3 tests/testdata/synth_caseD_lame.mp3 tests/testdata/synth_caseD.DAT tests/testdata/synth_caseD.EXT \
    "$d/made.EXT" "$d/made.2EX" "$d/made.jpg" "$d/small.pdb" "$d/stick.pdb" > "$d/out.txt" &&
    [ "$(wc -l < "$d/out.txt")" = 13 ] &&
    grep -v '^#' tests/testdata/readers_a63.txt | diff - "$d/out.txt"
}
ok64() {
  grep -a -E '^PASSED: ([0-9]+ checks, )?0 failure\(s\)$' "$1" > /dev/null || {
    grep -a -E '^ *FAIL|^FAILED' "$1" | head -5
    return 1
  }
  [ "$(grep -a -c '^  ok ' "$1")" = "$2" ] || {
    echo "$(grep -a -c '^  ok ' "$1") checks, not $2"
    return 1
  }
}
run64() {
  local out="$1" n="$2" how said='ThreadSanitizer|AddressSanitizer|LeakSanitizer|runtime error: '
  shift 2
  "$@" > "$out" 2> "$out.err"
  how=$?
  if grep -a -q -r -E "$said" "$(dirname "$out")"; then
    echo "a sanitizer's report:"
    grep -a -r -h -E "$said" "$(dirname "$out")" | head -4 | cut -c1-160
    return 1
  fi
  ok64 "$out" "$n" || {
    echo "it ended with $how"
    return 1
  }
  [ $how = 0 ] || {
    echo "it passed, and ended with $how"
    return 1
  }
}
chk parts.host "the one reader for a file's length, its parts and its numbers" \
  "rm -rf '$W/pa64' &&
   mkdir -p '$W/pa64' &&
   gcc -O2 -std=gnu11 -Isrc -o '$W/parts' tests/parts_test.c &&
   run64 '$W/pa64/h.txt' 26 '$W/parts' '$W/pa64' &&
   gcc -O1 -g -std=gnu11 -Isrc -fsanitize=address,undefined -fno-sanitize-recover=undefined -o '$W/parts_san' tests/parts_test.c &&
   run64 '$W/pa64/s.txt' 26 '$W/parts_san' '$W/pa64'"
chk readers.host "every file is read as release A63 read it, 200 damaged copies of each too" \
  "gcc -O2 -std=gnu11 -fwrapv -DNDEBUG -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/readers' tests/readers_test.c $MAD -lm &&
   rd64 '$W/readers' &&
   san64 '$W/readers_san' tests/readers_test.c &&
   rd64 '$W/readers_san'"
chk limits.host "nothing in a file, nor what the other player says of one, uses up the memory" \
  "rm -rf '$W/li64' &&
   mkdir -p '$W/li64' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/limits' tests/limits_test.c $MAD -lpthread -lm &&
   run64 '$W/li64/h.txt' 62 '$W/limits' '$W/li64' tests/testdata &&
   san64 '$W/limits_san' tests/limits_test.c &&
   run64 '$W/li64/s.txt' 62 '$W/limits_san' '$W/li64' tests/testdata"
chk aulog.lost "the sound never stops for good unnoticed: the output is opened again, and the screen says so" \
  "rm -rf '$W/al64' &&
   mkdir -p '$W/al64' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/aulost' tests/aulog_test.c $MAD -lpthread -lm &&
   run64 '$W/al64/h.txt' 19 '$W/aulost' '$W/al64' --lost &&
   san64 '$W/aulost_san' tests/aulog_test.c &&
   run64 '$W/al64/s.txt' 19 '$W/aulost_san' '$W/al64' --lost &&
   words 1"
chk libcut.host "a library cut short says so, on every screen" \
  "rm -rf '$W/lc64' &&
   mkdir -p '$W/lc64' &&
   gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/libcut' tests/libcut_test.c $MAD -lpthread -lm &&
   run64 '$W/lc64/h.txt' 19 '$W/libcut' '$W/lc64' &&
   san64 '$W/libcut_san' tests/libcut_test.c &&
   run64 '$W/lc64/s.txt' 19 '$W/libcut_san' '$W/lc64'"
chk damaged.x32 "the same five (parts, readers, limits, aulog --lost, libcut) as 32-bit binaries" \
  "rm -rf '$W/x64' &&
   mkdir -p '$W/x64' &&
   $X32 -Isrc -o '$W/x64/parts' tests/parts_test.c &&
   run64 '$W/x64/p.txt' 26 '$W/x64/parts' '$W/x64' &&
   for t in readers_test limits_test aulog_test libcut_test; do
     $X32 -DNDEBUG -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/x64/'\$t tests/\$t.c $MAD ||
     exit 1;
   done &&
   rd64 '$W/x64/readers_test' &&
   run64 '$W/x64/l.txt' 62 '$W/x64/limits_test' '$W/x64' tests/testdata &&
   run64 '$W/x64/a.txt' 19 '$W/x64/aulog_test' '$W/x64' --lost &&
   run64 '$W/x64/c.txt' 19 '$W/x64/libcut_test' '$W/x64'"
if [ $QEMU_OK = 1 ]; then
  chk damaged.arm "the same five as compiled for the unit" \
    "rm -rf '$W/r64' &&
     mkdir -p '$W/r64' &&
     $ARM -Isrc -o '$W/r64/parts' tests/parts_test.c src/atomics_mt.c -lpthread &&
     run64 '$W/r64/p.txt' 26 qemu-arm-static '$W/r64/parts' '$W/r64' &&
     for t in readers_test limits_test aulog_test libcut_test; do
       $ARM -DNDEBUG -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o '$W/r64/'\$t tests/\$t.c $MAD src/atomics_mt.c -lpthread -lm ||
       exit 1;
     done &&
     rd64 qemu-arm-static '$W/r64/readers_test' &&
     run64 '$W/r64/l.txt' 62 qemu-arm-static '$W/r64/limits_test' '$W/r64' tests/testdata &&
     run64 '$W/r64/a.txt' 19 qemu-arm-static '$W/r64/aulog_test' '$W/r64' --lost &&
     run64 '$W/r64/c.txt' 19 qemu-arm-static '$W/r64/libcut_test' '$W/r64'"
else need "damaged.arm: release A64's five tests as ARMv5 programs (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk damaged.tsan "the output lost and a library cut short, race-free under ThreadSanitizer" \
  "rm -rf '$W/ts64' &&
   mkdir -p '$W/ts64' &&
   SA='';
   setarch \$(uname -m) -R true 2>/dev/null &&
   SA=\"setarch \$(uname -m) -R\";
   for t in aulog_test:--lost:19 libcut_test::19; do
     n=\${t%%:*};
     k=\${t##*:};
     a=\${t#*:};
     a=\${a%:*};
     gcc -O1 -g -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -fsanitize=thread -o '$W/ts64/'\$n tests/\$n.c $MAD -lpthread -lm ||
     exit 1;
     run64 '$W/ts64/'\$n.txt \$k \$SA '$W/ts64/'\$n '$W/ts64' \$a ||
     exit 1;
   done"
chk source.file_sizes "no long for a size or a place in a file, and none cut to 32 bits unseen" \
  "python3 -I tests/filesize_check.py src --self-test &&
   python3 -I tests/filesize_check.py src &&
   printf 'unsigned f(unsigned long long x);\nunsigned f(unsigned long long x){ unsigned y=x; return y; }\n' > '$W/sh64.c' &&
   { $ARM -Wshorten-64-to-32 -c -o '$W/sh64a.o' '$W/sh64.c' 2>&1 | kept | grep -q 'Wshorten-64-to-32'; } &&
   $ARM -Wshorten-64-to-32 -ferror-limit=0 -DHAVE_CONFIG_H -Isrc/mp3 -c -o '$W/sh64.o' src/mdj_player.c 2> '$W/sh64.txt' &&
   python3 -I tests/filesize_check.py src --cut '$W/sh64.txt'"
section "test player 6l (FINDINGS Addendum 100): a synced deck that holds its tempo"
# t6l_build KIND TEST: tests/TEST.c into $W/t6l/TEST.KIND/bin. The tests that contain the player's source take libmad with them
t6l_build() {
  local kind=$1 t=$2 d="$W/t6l/$2.$1" inc="-Isrc" mad="" f
  rm -rf "$d"
  mkdir -p "$d" "$W/t6l/mado"
  case $t in
    syncclock_test | syncdeck_test | syncnet_test | loadoff_test | jumpwait_test | jumprace_test | pass_test | savejob_test | savesync_test | beatplan_test | aurules_test)
      inc="-DHAVE_CONFIG_H -Isrc -Isrc/mp3"
      mad="$MAD"
      ;;
  esac
  case $kind in
    host)
      gcc -O2 -std=gnu11 -fwrapv $inc -o "$d/bin" tests/$t.c $mad -lpthread -lm
      ;;
    san)
      if [ -n "$mad" ]; then
        for f in $MAD; do
          [ -f "$W/t6l/mado/$(basename $f .c).o" ] ||
            gcc -O1 -g -std=gnu11 -DHAVE_CONFIG_H -Isrc/mp3 -fwrapv -fsanitize=address -c $f -o "$W/t6l/mado/$(basename $f .c).o" || return 1
        done
        mad="$W/t6l/mado/*.o"
      fi
      gcc -O1 -g -std=gnu11 -fwrapv $inc -fsanitize=address,undefined -fno-sanitize-recover=all -o "$d/bin" tests/$t.c $mad -lpthread -lm
      ;;
    x32)
      $X32 $inc -o "$d/bin" tests/$t.c $mad
      ;;
    arm)
      $ARM $inc -o "$d/bin" tests/$t.c $mad src/atomics_mt.c -lpthread -lm
      ;;
    tsan)
      gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread $inc -o "$d/bin" tests/$t.c $mad -lpthread -lm
      ;;
  esac
}
# t6l KIND TEST CHECKS [ARGUMENTS]: built, run, passed, with that many checks made. {D} in the arguments is the run's own folder
t6l() {
  local kind=$1 t=$2 n=$3 d="$W/t6l/$2.$1" how=""
  shift 3
  t6l_build $kind $t || return 1
  [ $kind = arm ] && how="qemu-arm-static"
  [ $kind = tsan ] && how="setarch $(uname -m) -R"
  $how "$d/bin" "${@//\{D\}/$d}" > "$d/out.txt" 2> "$d/err.txt" || {
    grep '^  FAIL' "$d/out.txt" || tail -3 "$d/err.txt"
    return 1
  }
  ! grep -q 'ThreadSanitizer' "$d/err.txt" &&
    grep -qx 'PASSED: 0 failure(s)' "$d/out.txt" &&
    [ $(grep -c '^  ok ' "$d/out.txt") = $n ]
}
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "tclk.$k" "the unit's slow kernel clock turned into true time ($k)" \
      "t6l $k tclk_test 30"
    chk "beatclk.$k" "our clock of the master's beat, and the log's line about it ($k)" \
      "t6l $k beatclk_test 63"
    chk "grid.$k" "the beat grid before a track's first beat ($k)" \
      "t6l $k grid_test 9"
    chk "beatplan.$k" "what is to become of our next beat for the others: each reason of the decision, at its bounds ($k)" \
      "t6l $k beatplan_test 65"
    chk "aurules.$k" "the audio thread by ten rules, on a sound card that fails, runs dry and comes back ($k)" \
      "t6l $k aurules_test 11 $([ $k = host ] && echo 2000 || echo 100)"
    chk "syncclock.$k" "BEAT SYNC between two units on their slow clocks ($k)" \
      "t6l $k syncclock_test 67 {D}"
    chk "syncdeck.$k" "a synced deck as the DJ meets it ($k)" \
      "t6l $k syncdeck_test 410 {D}"
    chk "syncnet.$k" "three of our players on one network: who hears what of whom, and a deck in SYNC while two devices have one number ($k)" \
      "t6l $k syncnet_test 35 {D}"
    chk "deckskip.$k" "what BEAT SYNC needs of the deck: the skip and the timed start, to the sample ($k)" \
      "t6l $k deckskip_test 40"
    chk "slipkeys.$k" "SLIP, the hot cues, the loop keys and REV as a CDJ has them: where the music is after each key ($k)" \
      "t6l $k slipkeys_test 122"
    chk "loadsync.$k" "the MASTER's track changes while another player follows in sync ($k)" \
      "[ -d '$W/t6l/stick' ] ||
       python3 -I tests/synth_stick.py '$W/t6l/stick' --long 120 > /dev/null;
       t6l $k loadoff_test 23 '$W/t6l/stick' {D} sync"
  else
    need "tclk.arm, beatclk.arm, grid.arm, beatplan.arm, aurules.arm, syncclock.arm, syncdeck.arm, syncnet.arm, deckskip.arm, slipkeys.arm, loadsync.arm: ARMv5 tclk_test, beatclk_test, grid_test, beatplan_test, aurules_test, syncclock_test, syncdeck_test, syncnet_test, deckskip_test, slipkeys_test and loadoff_test's sync part (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
chk loadsync.tsan "the same loads, race-free under ThreadSanitizer" \
  "[ -d '$W/t6l/stick' ] ||
   python3 -I tests/synth_stick.py '$W/t6l/stick' --long 120 > /dev/null;
   t6l tsan loadoff_test 23 '$W/t6l/stick' {D} sync &&
   ! grep -q 'ThreadSanitizer' '$W/t6l/loadoff_test.tsan/loadoff.log'"
if [ -f "$W/pl_packets.txt" ]; then
  chk beatclk.real "a real CDJ and a real mixer as master: our deck follows them" \
    "t6l host beatclk_test 2 real '$W/pl_packets.txt'"
else pskip "beatclk.real: a real CDJ and mixer as master (MDJ_REAL/prolink: section 6)"; fi
chk plnet.priority "the beat thread runs between the 1 ms reader and the audio thread, or the player does not build" \
  "words 2 &&
   rm -rf '$W/t6l/prio' &&
   mkdir -p '$W/t6l/prio' &&
   for p in 40 50; do
     cp -a src '$W/t6l/prio/src' &&
     sed -i -E 's/^([[:space:]]*#[[:space:]]*define[[:space:]]+MDJ_BEAT_PRIO[[:space:]]+)45\\b/\\1'\$p'/' '$W/t6l/prio/src/dj/mdj_plnet.h' &&
     ! gcc -fsyntax-only -std=gnu11 -DHAVE_CONFIG_H -I'$W/t6l/prio/src/mp3' '$W/t6l/prio/src/mdj_player.c' 2> '$W/t6l/prio/err' &&
     grep -q 'the beat thread runs between the two' '$W/t6l/prio/err' &&
     rm -rf '$W/t6l/prio/src' ||
     exit 1;
   done"
if [ "$(beat_priority "$W/plnet_prio.txt")" != refused ]; then
  # needs: plnet.host
  chk threads.one_cpu "on one processor, as on the unit, the kernel gives the beat thread SCHED_FIFO 45 and every other thread still gets its turn" \
    "rm -rf '$W/one_cpu' &&
     mkdir -p '$W/one_cpu/work' &&
     CPU=\$(taskset -cp \$\$ | grep -o '[0-9]*\$') &&
     gcc -O2 -std=gnu11 -fwrapv -Isrc -o '$W/one_cpu/plnet_test' tests/plnet_test.c -lpthread -lm &&
     taskset -c \$CPU '$W/one_cpu/plnet_test' > '$W/one_cpu/plnet.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/one_cpu/plnet.txt' &&
     [ \"\$(beat_priority '$W/one_cpu/plnet.txt')\" = granted ] &&
     [ \$(grep -c '^  ok ' '$W/one_cpu/plnet.txt') = \$(grep -c '^  ok ' '$W/plnet_prio.txt') ] &&
     taskset -c \$CPU '$W/beatwait_test' > '$W/one_cpu/beatwait.txt' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/one_cpu/beatwait.txt' &&
     grep -q 'its priority here: SCHED_FIFO 45, as on the unit' '$W/one_cpu/beatwait.txt' &&
     [ \$(grep -c '^  ok ' '$W/one_cpu/beatwait.txt') = \$(grep -c '^  ok ' '$W/beatwait_test.out') ] &&
     taskset -c \$CPU '$W/rdmain' tests/testdata '$W/one_cpu/work' > '$W/one_cpu/rdmain.txt' 2> '$W/one_cpu/rdmain.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/one_cpu/rdmain.txt' &&
     [ \$(grep -c '^  ok ' '$W/one_cpu/rdmain.txt') = \$(grep -c '^  ok ' '$W/rdmain.txt') ] &&
     cp -a '$W/t6l/stick' '$W/one_cpu/stick' &&
     taskset -c \$CPU '$W/t6l/loadoff_test.host/bin' '$W/one_cpu/stick' '$W/one_cpu/work' sync > '$W/one_cpu/loadsync.txt' 2> '$W/one_cpu/loadsync.err' &&
     grep -qx 'PASSED: 0 failure(s)' '$W/one_cpu/loadsync.txt' &&
     [ \$(grep -c '^  ok ' '$W/one_cpu/loadsync.txt') = \$(grep -c '^  ok ' '$W/t6l/loadoff_test.host/out.txt') ]"
else need "threads.one_cpu: the thread tests on one processor, the beat thread at SCHED_FIFO 45: this kernel gives this run no real-time priority (root has one; an unprivileged container has not)"; fi
chk sync_faults.self "the sync's tests, tested: one fault of each kind, each caught by its test" \
  "mkdir -p '$W/t6l' &&
   python3 -I tests/sync_faults.py '$W/t6l/faults' --fit > '$W/t6l/faults_fit.txt' &&
   says '$W/t6l/faults_fit.txt' '310 faults, 0 that no longer fit' &&
   python3 -I tests/sync_faults.py '$W/t6l/faults' --few > '$W/t6l/faults.txt' &&
   grep -q '^38 faults, 38 caught\$' '$W/t6l/faults.txt'"
chk oldkernel.programs "the tests that run on an emulated old kernel by hand (tools/oldkernel/) build for the unit's processor" \
  "bash ../tools/oldkernel/build.sh '$ROOT' '$W/oldkernel' > '$W/oldkernel.txt' 2>&1 &&
   says '$W/oldkernel.txt' 'OLD KERNEL PROGRAMS BUILT: 24, for 27 runs'"
chk oldkernel.archive "... and pack with the box's own BusyBox and C library into the archive that kernel starts from" \
  "python3 -I -B ../tools/oldkernel/initramfs.py '$W/oldkernel.cpio.gz' '$W/oldkernel' tests/testdata '$BBROOT' > '$W/oldkernel_archive.txt' &&
   grep -q '^OLD KERNEL ARCHIVE WRITTEN: ' '$W/oldkernel_archive.txt' &&
   gzip -t '$W/oldkernel.cpio.gz'"
chk oldkernel.judge "... and what that machine says is judged right, a failure behind an unfinished line too" \
  "python3 -I -B ../tools/oldkernel/judge.py --selftest > '$W/oldkernel_judge.txt' 2>&1 &&
   says '$W/oldkernel_judge.txt' 'OLD KERNEL JUDGE PASSED: 11 cases of 11, 27 runs on the list'"
section "release A64, three fixes on the screens (FINDINGS Addendum 104; DECISIONS W69)"
answers() {   # NAME COUNT TEST PROGRAM...: that test of tests/ with that build; COUNT results, all "ok". text_check.py asks tests/text_test.c, the player's own functions, and knows the
  local out="$W/$1.txt" right      # answers from elsewhere; odd_tracks.py has the whole player load tracks that are not the usual ones
  python3 -I -B "tests/$3" "${@:4}" > "$out" 2>&1 || { tail -5 "$out"; return 1; }
  right=$(grep -c '^  ok ' "$out")
  [ "$right" = "$2" ] || { echo "$right results, not $2: a check came or went ($out)"; return 1; }
}
chk letters.host "names in 34 languages, whole and broken, from the export to the screen and to their place in the lists" \
  "gcc -O2 -std=gnu11 -fwrapv -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Wno-format-truncation -Werror -Isrc -o '$W/text_test' tests/text_test.c -lm &&
   answers letters_host 46 text_check.py '$W/text_test'"
chk letters.san "the same under ASan+UBSan: no byte is read past a name's end" \
  "gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc -o '$W/text_san' tests/text_test.c -lm &&
   answers letters_san 46 text_check.py '$W/text_san'"
chk letters.x32 "the same as 32-bit code" \
  "$X32 -Isrc -o '$W/text32' tests/text_test.c && answers letters_x32 46 text_check.py '$W/text32'"
if [ $QEMU_OK = 1 ]; then
  chk letters.arm "the same as compiled for the unit, under qemu-arm" \
    "$ARM -Isrc -o '$W/arm/text_test.armv5' tests/text_test.c src/atomics_mt.c -lm &&
     answers letters_arm 46 text_check.py qemu-arm-static '$W/arm/text_test.armv5'"
else need "letters.arm: the letters as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk letters.screens "the eleven screens of these fixes are the approved ones, drawn by the player under ASan+UBSan" \
  "python3 -I -B tests/screens.py check --player '$W/player_san' --run '$W/letters_screens' not_analysed plain_start plain_half plain_end usb_tracks usb_playlist list_accents list_alphabets list_playlists title_russian title_greek > '$W/letters_screens.txt' ||
   { tail -5 '$W/letters_screens.txt'; false; }"
chk odd_tracks.host "tracks that are not the usual ones, picked in the whole player: long paths in four scripts, an analysis that is there in part" \
  "answers odd_tracks_host 21 odd_tracks.py '$W/mdj_player'"
chk odd_tracks.san "the same under ASan+UBSan" \
  "answers odd_tracks_san 21 odd_tracks.py '$W/player_san'"
chk odd_tracks.x32 "the same from the 32-bit player" \
  "answers odd_tracks_x32 21 odd_tracks.py '$W/player32'"
if [ $QEMU_OK = 1 ]; then
  chk odd_tracks.arm "the same from the ARMv5 player that goes into the images, under qemu-arm" \
    "answers odd_tracks_arm 21 odd_tracks.py qemu-arm-static '$W/arm/mdj_player.armv5'"
else need "odd_tracks.arm: the tracks that are not the usual ones, from the ARMv5 player (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
letters_cost() {   # WHAT LOW HIGH: the unit's instructions with names that are not plain, counted as cost.library_sort and cost.browser_frame count theirs: "sort", 4,000 in Latin, Greek and Cyrillic letters;
  local file="$W/bigall.pdb" names=4000 from to n=1      # "broken", the sort of 500 that are no text; "frame", one of the browser's with the first ones
  [ "$1" != broken ] || { file="$W/bigbroken.pdb"; names=500; }
  if [ "$1" != frame ]; then
    brbench_says "sort: $names tracks by title" sort "$file" || { echo "the bench does not say it sorted them"; return 1; }
    from=$(count brbench_sym load "$file"); to=$(count brbench_sym sort "$file")
  else
    n=10
    brbench_says '10 frames of the browser \(the tracks\), 4000 tracks, .*' frames "$file" 0 10 || { echo "the bench does not say it drew them"; return 1; }
    from=$(count brbench_sym frames "$file" 0 0); to=$(count brbench_sym frames "$file" 0 10)
  fi
  are_counts "$from" "$to" || return 1
  figure "$(((to-from)/n)) ARM instructions, $2 to $3 allowed"
  [ $(((to-from)/n)) -ge "$2" ] && [ $(((to-from)/n)) -le "$3" ]
}
if [ $QEMU_OK = 1 ]; then
  # needs: cost.library_build
  chk letters.cost_sort "names with accents, Greek and Cyrillic do not make the sort expensive: 4,000 of them" \
    "python3 -I tests/bigpdb.py '$W/bigall.pdb' 4000 50 80 --letters && letters_cost sort 5000000 30000000"
  # needs: cost.library_build letters.cost_sort
  chk letters.cost_frame "nor the browser's frame that shows them" \
    "letters_cost frame 100000 700000"
  # needs: cost.library_build
  chk letters.cost_broken "nor do names that are no text: 500 titles of 95 bytes that never begin a letter, 90 of them the same" \
    "python3 -I tests/bigpdb.py '$W/bigbroken.pdb' 500 4 8 --broken && letters_cost broken 1000000 10000000"
else need "letters.cost_sort, letters.cost_frame, letters.cost_broken: what the letters cost on the ARM926: qemu-arm and brbench"; fi
section "release A64, the deck (FINDINGS Addendum 105)"
deck_part() {   # N COUNT: part [N] of tests/transport_test.c made COUNT checks in the host's run above
  local made
  made=$(awk -v part="[$1]" 'index($0, part) == 1 { on = 1; next } /^(\[|TRANSPORT)/ { on = 0 } on && /^  ok / { n++ } END { print n + 0 }' "$W/transport_test.out")
  [ "$made" = "$2" ] || { echo "transport_test [$1]: $made checks, not $2"; return 1; }
}
chk transport.loops "a loop set by its button runs from wherever in the beat it is pressed, in phase and without a click: every size at every sixteenth of a beat" \
  "deck_part 9 19 && deck_part 10 3 && deck_part 11 4 && deck_part 12 17"
deck_check() {   # NAME PLAYER...: tests/deck_check.py with that player, in a folder of its own; its 187 checks
  local out="$W/deck_check_$1.txt" dir="$W/deck_check_$1"; shift
  python3 -I -B tests/deck_check.py "$dir" "$@" > "$out" || { grep '^  FAIL' "$out"; tail -2 "$out"; return 1; }
  ok64 "$out" 187
}
chk deck_check.host "the deck as the DJ meets it, on the screen, the lights and the stick: My Settings taken once, by their content, whatever the unit's dates say" \
  "deck_check pc '$W/mdj_player'"
chk deck_check.san "the same under ASan+UBSan" \
  "deck_check san '$W/player_san'"
chk deck_check.x32 "the same from the 32-bit player" \
  "deck_check x32 '$W/player32'"
if [ $QEMU_OK = 1 ]; then
  chk deck_check.arm "the same from the ARMv5 player that goes into the images, under qemu-arm" \
    "deck_check arm qemu-arm-static '$W/arm/mdj_player.armv5'"
else need "deck_check.arm: deck_check.arm (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk deck_check.tsan "the same under ThreadSanitizer, race-free with NO suppression: a load's thread hands the deck the library's BPM" \
  "gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc/mp3 -o '$W/deck_player_tsan' src/mdj_player.c $MAD -lpthread -lm &&
   deck_check tsan setarch \$(uname -m) -R '$W/deck_player_tsan' &&
   ! grep -l ThreadSanitizer '$W'/deck_check_tsan/run_*/log.txt"
deck_walk() {   # KIND: tests/walk_test.c built so, on a stick of its own; its 33 checks
  local d="$W/walk_$1" how=""
  rm -rf "$d"
  mkdir -p "$d/w"
  python3 -I -B tests/synth_stick.py "$d/stick" --long 120 > /dev/null || return 1
  case $1 in
    pc) gcc -O2 -std=gnu11 -fwrapv -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o "$d/bin" tests/walk_test.c $MAD -lpthread -lm ;;
    san) san64 "$d/bin" tests/walk_test.c ;;
    x32) $X32 -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o "$d/bin" tests/walk_test.c $MAD ;;
    arm) $ARM -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o "$d/bin" tests/walk_test.c $MAD src/atomics_mt.c -lpthread -lm; how=qemu-arm-static ;;
    tsan) gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=thread -DHAVE_CONFIG_H -Isrc -Isrc/mp3 -o "$d/bin" tests/walk_test.c $MAD -lpthread -lm; how="setarch $(uname -m) -R" ;;
  esac
  $how "$d/bin" "$d/stick" "$d/w" > "$d/out.txt" 2> "$d/err.txt" || { grep '^  FAIL' "$d/out.txt"; tail -3 "$d/err.txt"; return 1; }
  ! grep -q ThreadSanitizer "$d/err.txt" "$d/w/loadoff.log" && ok64 "$d/out.txt" 33
}
chk walk.host "TRACK SEARCH and CONTINUE past the tracks that cannot be played, on the player's own threads" \
  "deck_walk pc"
chk walk.san "the same under ASan+UBSan" \
  "deck_walk san"
chk walk.x32 "the same as a 32-bit program" \
  "deck_walk x32"
if [ $QEMU_OK = 1 ]; then
  chk walk.arm "the same as compiled for the unit, under qemu-arm" \
    "deck_walk arm"
else need "walk.arm: walk.arm (qemu-arm-static cannot run a static ARM binary here — see section 8)"; fi
chk walk.tsan "the same under ThreadSanitizer, race-free with NO suppression" \
  "deck_walk tsan"
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "jumpwait.$k" "with QUANTIZE a hot cue, RELOOP and SLIP's way back wait for their place in the beat, to the sample, and a halved loop plays its beat out" \
      "t6l $k jumpwait_test 238 {D}"
  else
    need "jumpwait.arm: what waits for the beat, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
for k in host san tsan; do
  chk "jumprace.$k" "hot cues and RELOOP on the panel while the deck plays, on the player's own threads: the beat runs on through every jump in the sound" \
    "t6l $k jumprace_test 10 {D}"
done
# same_record KIND...: the deck's random play had the same record in each of these builds
same_record() {
  local k one="" all=""
  for k in "$@"; do
    one="$(grep '^THE RECORD: ' "$W/t6l/deckplay_test.$k/out.txt")" || return 1
    all+="$k: $one"$'\n'
  done
  [ "$(grep -c "${one#*: }" <<< "$all")" = $# ] || {
    echo "$all"
    return 1
  }
}
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "deckplay.$k" "the deck's random play: whatever is pressed, and whatever befalls it, the deck keeps its rules ($k)" \
      "t6l $k deckplay_test 2 1 200"
  else
    need "deckplay.arm: the deck's random play, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
# needs: deckplay.host deckplay.san deckplay.x32 deckplay.arm
chk deckplay.same "all that the deck knows, answers and gives out in that play is the same in each of these builds" \
  "same_record host san x32 $([ $QEMU_OK = 1 ] && echo arm)"
chk deck_beside.self "two versions of the deck side by side: the deck beside itself is the same, and planted faults are noticed" \
  "python3 -I -B tests/deck_beside.py '$W/deck_beside' . . plays=60 > '$W/deck_beside.txt' &&
   says '$W/deck_beside.txt' '60 plays of 150 actions (host): the same after every action' &&
   python3 -I -B tests/deck_beside.py '$W/deck_beside' --few plays=60 > '$W/deck_beside_few.txt' &&
   says '$W/deck_beside_few.txt' '8 faults, 8 noticed in 60 plays'"
chk deck_faults.self "the deck's tests, tested" \
  "python3 -I -B tests/deck_faults.py '$W/deck_faults' --fit > '$W/deck_faults_fit.txt' &&
   says '$W/deck_faults_fit.txt' '466 faults, 0 that no longer fit' &&
   python3 -I -B tests/deck_faults.py '$W/deck_faults' --few > '$W/deck_faults.txt' &&
   grep -q '^22 faults, 22 caught\$' '$W/deck_faults.txt'"
# release A64, the round of fixes after the independent review (FINDINGS Addendum 102 §12): a damaged FLAC, and the checks' own eyes. They stand after the others, so that the line numbers
# cited above stay valid
flac() {   # KIND CHECKS [ARGUMENTS]: tests/flac_test.c built that way and run through run64, in a folder of its own
  local kind=$1 n=$2 d="$W/flac_$1" how="" in="-DHAVE_CONFIG_H -Isrc -Isrc/mp3"
  shift 2
  rm -rf "$d"
  mkdir -p "$d"
  case $kind in
    host) gcc -O2 -std=gnu11 -fwrapv $in -o "$d.bin" tests/flac_test.c $MAD -lpthread -lm ;;
    san) san64 "$d.bin" tests/flac_test.c ;;
    x32) $X32 -DNDEBUG $in -o "$d.bin" tests/flac_test.c $MAD ;;
    arm) $ARM -DNDEBUG $in -o "$d.bin" tests/flac_test.c $MAD src/atomics_mt.c -lpthread -lm && how=qemu-arm-static ;;
    tsan) gcc -O1 -g -std=gnu11 -fwrapv $in -fsanitize=thread -o "$d.bin" tests/flac_test.c $MAD -lpthread -lm && how="setarch $(uname -m) -R" ;;
  esac || return 1
  run64 "$d/out.txt" "$n" $how "$d.bin" "$d" tests/testdata "$@"
}
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "flac.$k" "a FLAC that is damaged, or goes on with another file's bytes, plays what is left of it, each frame in its place, silence for what is missing" \
      "flac $k 54"
  else
    need "flac.arm: a damaged FLAC as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
chk flac.tsan "the same player's part race-free: the decoder's thread in the middle of a search, and the main loop that ends it" \
  "flac tsan 5 --player"
ended() {   # tests/ended.c, a test that ends the way it is told to: run64 takes the good one, and refuses each of the others for its reason
  local d="$W/ended" how with run why
  rm -rf "$d"
  for with in none address thread; do
    mkdir -p "$d"
    gcc -O0 -g $([ $with = none ] || echo -fsanitize=$with) -o "$d/$with" tests/ended.c -lpthread || return 1
  done
  while read -r how with why; do
    run=""
    [ $with = thread ] && run="setarch $(uname -m) -R"
    mkdir -p "$d/$how"
    if run64 "$d/$how/out.txt" 2 $run "$d/$with" "$d/$how" "$how" > "$d/$how.txt"; then
      [ "$how" = good ] || { echo "$how: taken for a pass"; return 1; }
    else
      grep -q "$why" "$d/$how.txt" || { echo "$how: refused, but not for '$why'"; cat "$d/$how.txt"; return 1; }
    fi
  done <<'HOW'
good none (never)
leak address LeakSanitizer
race thread ThreadSanitizer
exit none ended with 3
short none 1 checks, not 2
fail none FAIL three
HOW
}
chk checks.ended "the checks tested: run64 takes a test that passed, and refuses one that leaks, one that races and says so in a log of its own" \
  "ended"
section "release A65, what a stick carries on (FINDINGS Addendum 108)"
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "settings.$k" "the settings' file as release A64 has written it: read, and written again byte for byte ($k)" \
      "t6l $k settings_test 7 {D}"
  else
    need "settings.arm: the settings' file, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
section "release A65, the player's real main: its start, a pass, its end (FINDINGS Addendum 108)"
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "pass.$k" "one pass of the main loop as the unit makes it, on stand-ins: each of its lines does its work, when that is due and not before" \
      "t6l $k pass_test 55 {D}/w"
  else
    need "pass.arm: the main loop's pass, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
# the save's job (FINDINGS Addendum 111): each of its steps takes a third of a second of that unit's time, and the sessions at random are 20 of 60 things
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "savejob.$k" "what goes to the stick is written by a job: the main loop waits for nothing of it, whatever happens at each step of a save ($k)" \
      "t6l $k savejob_test 59 {D}/w"
    chk "savesync.$k" "one of two players saves onto a slow stick, and the other one in SYNC with it hears nothing of that ($k)" \
      "t6l $k savesync_test 4 {D}"
  else
    need "savejob.arm, savesync.arm: the save's job, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
chk savejob.tsan "the save's job and all that goes on beside it, race-free under ThreadSanitizer" \
  "t6l tsan savejob_test 59 {D}/w &&
   t6l tsan savesync_test 4 {D}"
# the player with a pretend unit around it: tests/ways_unit.c has the C library's names. (The checked calls of a fortified build would go past it.) Nothing
# of it is started before ways_asked has seen that the player asks for nothing else that could reach a device of this computer
WAYS="-U_FORTIFY_SOURCE -DHAVE_CONFIG_H -Isrc -Isrc/mp3"
ways_asked() {
  [ ! -f "$W/ways_asked.ok" ] || return 0
  gcc -O2 -std=gnu11 -fwrapv $WAYS -c -o "$W/ways_player.o" src/mdj_player.c &&
    gcc -O2 -std=gnu11 -fwrapv $WAYS -c -o "$W/ways_unit.o" tests/ways_unit.c || return 1
  python3 -I -B tests/ways_test.py --asks "$W/ways_player.o" "$W/ways_unit.o" > "$W/ways_asked.txt" || {
    cat "$W/ways_asked.txt"
    return 1
  }
  # (and a program that asks for system() is not let through)
  echo 'int system(const char *); int main(void) { return system("true"); }' | gcc -x c -c -o "$W/ways_planted.o" - &&
    ! python3 -I -B tests/ways_test.py --asks "$W/ways_planted.o" "$W/ways_unit.o" > "$W/ways_planted.txt" &&
    grep -q 'but what of system?' "$W/ways_planted.txt" || { echo "a call of system() was let through"; return 1; }
  mv "$W/ways_asked.txt" "$W/ways_asked.ok"
}
ways() {   # KIND: that player built so, and sent all its ways
  local kind=$1 d="$W/ways.$1" how="" src="src/mdj_player.c tests/ways_unit.c $MAD"
  ways_asked || return 1
  mkdir -p "$d"
  case $kind in
    host) gcc -O2 -std=gnu11 -fwrapv $WAYS -o "$d/player" $src -lpthread -lm ;;
    san) gcc -O1 -g -std=gnu11 -fwrapv -fsanitize=address,undefined -fno-sanitize-recover=all $WAYS -o "$d/player" $src -lpthread -lm ;;
    x32) $X32 $WAYS -o "$d/player" $src ;;
    arm) $PLAYER_ARM $WAYS -o "$d/player" $src src/atomics_mt.c -lpthread ;;
  esac || return 1
  [ $kind = arm ] && how="qemu-arm-static"
  python3 -I -B tests/ways_test.py "$d" $how "$d/player" > "$d/out.txt" || {
    grep '^  FAIL' "$d/out.txt"
    return 1
  }
  grep -qx 'PASSED: 0 failure(s)' "$d/out.txt" && [ $(grep -c '^  ok ' "$d/out.txt") = 296 ]
}
for k in host san x32 arm; do
  if [ $k != arm ] || [ $QEMU_OK = 1 ]; then
    chk "ways.$k" "the player's real main by 29 ways, in through its start and out again, on a pretend unit: the exit code and the note by which the stock app comes back" \
      "ways $k"
  else
    need "ways.arm: the player's real main, as compiled for the unit (qemu-arm-static cannot run a static ARM binary here — see section 8)"
  fi
done
chk pass_faults.self "the tests of the player's real main, tested" \
  "python3 -I -B tests/pass_faults.py '$W/pass_faults' --fit > '$W/pass_faults_fit.txt' &&
   says '$W/pass_faults_fit.txt' '151 faults, 0 that no longer fit' &&
   python3 -I -B tests/pass_faults.py '$W/pass_faults' --few > '$W/pass_faults.txt' &&
   grep -q '^22 faults, 22 caught\$' '$W/pass_faults.txt'"
# a picture that Sander has not seen counts as approved until he says otherwise (DECISIONS W65). So every run names them, and the one that clears a player above all
python3 -I -B tests/screens.py unseen | sed 's/^/        /'
cd "$ROOT"

section "10. docs"
chk docs.player_files "every file of the player is listed in player/README.md, in its own words" \
  "docs_player_files"
chk docs.tools "every firmware/ and tools/ script is listed in README.md" \
  "docs_tools"
chk docs.current_release "the public front page and guide name the release that docs/RELEASES.md has as cleared" \
  "python3 -I -B tools/gate_checks.py --release > '$W/current_release.txt' 2>&1"
chk docs.record "every addendum has its file and its line in the index, and nothing else stands in the record" \
  "python3 -I -B tools/gate_checks.py --record > '$W/record.txt' 2>&1"
chk docs.manual "the manual's button table is what the player's own keymap says, and its pictures are the approved screens" \
  "python3 -I -B tools/manual/buttons.py '$ROOT' --check > '$W/manual_buttons.txt' 2>&1 &&
   python3 -I -B tools/manual/pictures.py '$ROOT' --check > '$W/manual_pictures.txt' 2>&1"
chk hook.self "what is looked at before each commit: a wrong pin, an addendum without its line, C not laid out and a name of the library are refused" \
  "if public_copy; then
     figure 'the public copy has no such hook';
   else
     python3 -I -B maint/hooks/test_pre_commit.py '$W/hook' '$PDB' > '$W/hook.txt' 2>&1 &&
     if [ -x '${CLANG_FORMAT:-$HOME/.cache/mdj/clang-format-22.1.8/clang-format}' ]; then
       says '$W/hook.txt' 'HOOK TESTS PASSED: 35 cases';
     else
       says '$W/hook.txt' 'HOOK TESTS PASSED: 29 cases, none of the layout (clang-format 22.1.8 is not here)';
     fi;
   fi"
chk private.outside "the run left no file outside its folder that names anything of the library" \
  "python3 -I -B tools/gate_private.py --outside '$PDB' '$W/tree.before' > '$W/outside.txt' 2>&1"
chk tree.unchanged "the run left the tree as it found it, outside logs/ and .git/" \
  "tree_unchanged"
chk vm_check.at_end "at the end as at the start: this run still holds the gate VM's lock, no emulator runs" \
  "python3 -I tools/vm_quiet_check.py"

# --- the end --------------------------------------------------------------------------------------------------------

one_by_one                   # (should a group of checks side by side still be open: every result is told and counted)

# what was to run ran, or a line above gives the reason: with --only the checks asked for, else every check of --list
if [ ${#WANTED[@]} = 0 ]; then
  printf '%s\n' "${RAN[@]}" > "$W/ran.txt"
  printf '%s\n' "${CANNOT[@]}" > "$W/cannot.txt"
  python3 -I -B "$ROOT/tools/gate_checks.py" --account "$W/ran.txt" "$W/cannot.txt" > "$W/account.txt" 2>&1
  accounted=$?
  account="$(tail -1 "$W/account.txt")"
  if [ $accounted = 3 ]; then
    while read -r line; do fail "$line"; done < <(sed '$d' "$W/account.txt")
  elif [ $accounted != 0 ]; then
    fail "the checks that ran could not be held against --list: $account"
  fi
else
  missed=()
  for name in $names; do
    ran "$name" || { fail "$name: asked for or needed, and it did not run"; missed+=("$name"); }
  done
  if [ ${#missed[@]} -gt 0 ]; then
    echo "        because of what this call or this machine does not have:"
    printf '%s\n' "${CANNOT[@]}" | python3 -I -B "$ROOT/tools/gate_checks.py" --about "${missed[@]}" | sed 's/^/          /'
  fi
  account=""
fi
echo
echo "the slowest of ${#TOOK[@]} checks, in seconds; all together $(printf '%s\n' "${TOOK[@]}" | awk '{s += $1} END {printf "%.0f", s}'):"
printf '%s\n' "${TOOK[@]}" | LC_ALL=C sort -rn | head -12 | awk '{printf "  %8s  %s\n", $1, $2}'

if [ $fails -gt 0 ] || [ $KEEP = 1 ]; then
  echo "the work folder stays: $W ($(du -sh "$W" | cut -f1)). It holds copies of the owner's files: delete it when you have seen it"
else
  rm -rf "$W"
fi
[ -z "$account" ] || echo "$account"

if [ ${#WANTED[@]} -gt 0 ]; then
  echo "== a run with --only, ${#RAN[@]} check(s): $fails failure(s), $skips skip(s) — clears nothing =="
else
  if [ "${MDJ_DEV:-0}" = 1 ]; then verdict="DEVELOPMENT RUN (MDJ_DEV=1): clears nothing"
  elif [ $fails -gt 0 ]; then verdict="clears nothing"
  elif [ $skips -gt 0 ]; then
    verdict="the verify.sh gate holds for the instrumentation image; NOT for the add-on image, which carries the player"
    verdict="$verdict ($skips player check(s) skipped; MDJ_CLEAR=player requires them)"
  else
    verdict="no check skipped: the verify.sh gate holds for the instrumentation image and for the add-on image; clearing"
    verdict="$verdict either also takes the independent review and its step in SAFETY §4 (docs/RELEASES.md)"
  fi
  echo "== done: $fails failure(s), $skips skip(s) — $verdict =="
fi

# a development run and a run with --only never exit 0
if [ $fails = 0 ] && { [ "${MDJ_DEV:-0}" = 1 ] || [ ${#WANTED[@]} -gt 0 ]; }; then exit 99; fi
# more than 98 failures give 98: 99 is taken, and an exit code of 256 would read as 0
[ $fails -le 98 ] || fails=98
exit $fails
