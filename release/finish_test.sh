#!/usr/bin/env bash
# finish_test.sh — release/finish_release.sh, run on a copy of this tree in a folder NOT named mdj, with two stand-in images
# (random bytes) pinned in the copy's verify.sh, check_pins.py stubbed in the copy (it is not what is tested here) and a
# run's output made to pass (DECISIONS Q68 (2), (3); FINDINGS Addendum 82 §16). It wants:
#   - the 24 bad cases refused (exit 1, no log written, no delivery folder made): a FAIL or a skip line, verify exit 1, no
#     exit line, a done line with a failure or a skip, the v2 PASS line naming another hash, the add-on's PASS line gone; the
#     PASS line of any other check gone, or the line that holds the run against --list, a run with --only, and a PASS line without
#     a name, as they were up to release A63 (since release A64); an
#     image one byte off, check_pins failing, the tree changed after the run, no manifest, a LOG_NAME with a slash or a
#     leading dot, a DELIVER_DIR that exists, lies in the tree or in its logs/, no fifth argument (a former harness's 18,
#     work/fix12/check), and since release A59 a run without its time file, and one whose time file lacks its end;
#   - a run that passed finished: the log's header names the run's own date (the time file's start, 2026-11-14), not the
#     day of the finish; every zip entry under mdj/ (the copy's folder is called otherwise), the copy's files in it, no .git,
#     __pycache__ or .pyc; SHA256SUMS right;
#   - a run that ended the day after it started: the header names both days, "2026-11-14 to 2026-11-15".
# Before release A59 the header named the finish's day and the zip's folder the tree's: the good cases fail, as does the
# missing time file (the script finished without it).
#   release/finish_test.sh WORK      (WORK: a folder outside the tree, made here; deleted when the test passes)
# Prints one line per case and "FINISH TESTS PASSED: N checks" (exit 0; 31, which verify.sh's release.finish pins) or "FINISH TESTS
# FAILED: ..." (exit 1). One of the gate's own checkers (HANDOVER.md §7, since release A59).
set -u
SRC="$(cd "$(dirname "$0")/.." && pwd -P)"
H="${1:?usage: finish_test.sh WORK}"; [ -e "$H" ] && { echo "$H exists: give a new folder"; exit 2; }
H="$(realpath -m "$H")"; case "$H/" in "$SRC"/*) echo "WORK must be outside the tree"; exit 2;; esac
mkdir -p "$H/build" "$H/wd" || exit 2
T="$H/tree_not_mdj"; mkdir -p "$T"
(cd "$SRC" && tar --exclude=./.git --exclude=./logs -cf - .) | (cd "$T" && tar -xf -) || { echo "copy failed"; exit 2; }
mkdir -p "$T/logs"                                   # the main tree has logs/ (a release copy may not)
# what the zip must leave out, planted in the copy: ./.git, a __pycache__ and a .pyc
mkdir -p "$T/.git" "$T/player/__pycache__"; echo x > "$T/.git/HEAD"; echo y > "$T/player/__pycache__/m.cpython-312.pyc"; echo z > "$T/tools/stray.pyc"
head -c 4096 /dev/urandom > "$H/build/mdj_instrument_v2.gci"; head -c 4096 /dev/urandom > "$H/build/mdj_addon.gci"
V2=$(sha256sum "$H/build/mdj_instrument_v2.gci" | cut -c1-64); V3=$(sha256sum "$H/build/mdj_addon.gci" | cut -c1-64)
sed -i "s/^V2_SHA=[0-9a-f]\{64\}/V2_SHA=$V2/; s/^V3_SHA=[0-9a-f]\{64\}/V3_SHA=$V3/" "$T/verify.sh"
printf 'import os, sys\nprint("PINS stub")\nsys.exit(1 if os.environ.get("STUB_PINS_FAIL") else 0)\n' > "$T/release/check_pins.py"
# a release run's output that passed: a PASS line for every check of the copy's verify.sh, and the lines finish_release.sh reads
python3 -I -B "$T/tools/gate_checks.py" --names > "$H/names" || { echo "no list of the checks"; exit 2; }
grep -vx 'stock.busybox\|cuewrite.size_limit' "$H/names" > "$H/ran"            # (these two have no place in a release run as root)
{ echo "== 0. toolchain and inputs =="
  while read -r name; do
    case "$name" in
      image.v2_pinned) echo "  PASS  $name: ... and is BYTE-IDENTICAL to the released mdj_instrument_v2.gci (sha256 ${V2:0:8}..., docs/RELEASES.md) (0.0 s)";;
      image.addon_pinned) echo "  PASS  $name: ... and is BYTE-IDENTICAL to the recorded mdj_addon.gci (sha256 ${V3:0:8}..., docs/RELEASES.md) (0.0 s)";;
      *) echo "  PASS  $name: a stand-in's line (0.0 s)";;
    esac
  done < "$H/ran"
  echo; echo "== $(wc -l < "$H/names") checks on the list: $(wc -l < "$H/ran") ran, 0 refused, 2 without a place in this run (stock.busybox, cuewrite.size_limit) =="
  echo "== done: 0 failure(s), 0 skip(s) — no check skipped: the verify.sh gate holds =="; echo "verify exit 0"; } > "$H/wd/verify_run1.txt"
bash "$T/release/manifest.sh" "$T" > "$H/wd/manifest_before_run1.txt" || exit 2
printf 'start 2026-11-14T20:49:07Z\nend 2026-11-14T21:36:40Z\n' > "$H/wd/time_run1.txt"
fails=0; n=0
ck(){ n=$((n+1)); if [ "$1" = 0 ]; then echo "  ok    $2"; else echo "  FAIL  $2"; fails=$((fails+1)); fi; }
mk(){ sed "$2" "$H/wd/verify_run1.txt" > "$H/wd/verify_run$1.txt"; cp "$H/wd/manifest_before_run1.txt" "$H/wd/manifest_before_run$1.txt"
      cp "$H/wd/time_run1.txt" "$H/wd/time_run$1.txt"; }
mk 2 '3a\  FAIL  planted'; mk 3 '3a\  skip  planted'; mk 4 's/^verify exit 0$/verify exit 1/'
mk 5 's/^== done: 0 failure(s)/== done: 1 failure(s)/'; mk 6 "s/(sha256 ${V2:0:8}\.\.\./(sha256 e4af1e2f.../"
mk 7 '/BYTE-IDENTICAL to the recorded mdj_addon.gci/d'; mk 8 '/^verify exit /d'; mk 9 's/^== done: .*/== done: 0 failure(s), 1 skip(s) =/'
mk 10 ''; rm -f "$H/wd/time_run10.txt"
mk 11 ''; printf 'start 2026-11-14T20:49:07Z\n' > "$H/wd/time_run11.txt"
mk 13 '/^  PASS  deck\.host: /d'; mk 14 '/ checks on the list: /d'; mk 15 's/^== done: .*/== a run with --only, 3 check(s): 0 failure(s), 0 skip(s) — clears nothing ==/'
mk 16 's/^  PASS  deck\.host: /  PASS  /'
cp -a "$H/build" "$H/build_bad"; printf 'x' >> "$H/build_bad/mdj_addon.gci"
LOGH(){ [ -f "$T/logs/verify_addon.txt" ] && sha256sum "$T/logs/verify_addon.txt" | cut -c1-16 || echo none; }
F="$T/release/finish_release.sh"
neg(){ local name="$1"; shift; local before d="$H/del_$name"; before=$(LOGH)
  out=$("$@" 2>&1); rc=$?
  [ "$rc" != 0 ] && [ "$(LOGH)" = "$before" ] && [ ! -e "$d" ]; ck $? "refused: $name (exit $rc: $(echo "$out" | tail -1 | cut -c1-90))"; }
neg fail_line      bash "$F" 2 "$H/wd" "$H/build" "$H/del_fail_line" verify_addon.txt
neg skip_line      bash "$F" 3 "$H/wd" "$H/build" "$H/del_skip_line" verify_addon.txt
neg exit1          bash "$F" 4 "$H/wd" "$H/build" "$H/del_exit1" verify_addon.txt
neg done1fail      bash "$F" 5 "$H/wd" "$H/build" "$H/del_done1fail" verify_addon.txt
neg v2_prefix      bash "$F" 6 "$H/wd" "$H/build" "$H/del_v2_prefix" verify_addon.txt
neg v3_line_gone   bash "$F" 7 "$H/wd" "$H/build" "$H/del_v3_line_gone" verify_addon.txt
neg no_exit_line   bash "$F" 8 "$H/wd" "$H/build" "$H/del_no_exit_line" verify_addon.txt
neg done_1skip     bash "$F" 9 "$H/wd" "$H/build" "$H/del_done_1skip" verify_addon.txt
neg no_time_file   bash "$F" 10 "$H/wd" "$H/build" "$H/del_no_time_file" verify_addon.txt
neg time_no_end    bash "$F" 11 "$H/wd" "$H/build" "$H/del_time_no_end" verify_addon.txt
neg line_cut_out   bash "$F" 13 "$H/wd" "$H/build" "$H/del_line_cut_out" verify_addon.txt
neg no_account     bash "$F" 14 "$H/wd" "$H/build" "$H/del_no_account" verify_addon.txt
neg only_run       bash "$F" 15 "$H/wd" "$H/build" "$H/del_only_run" verify_addon.txt
neg no_name        bash "$F" 16 "$H/wd" "$H/build" "$H/del_no_name" verify_addon.txt
neg build_mismatch bash "$F" 1 "$H/wd" "$H/build_bad" "$H/del_build_mismatch" verify_addon.txt
neg pins_fail      env STUB_PINS_FAIL=1 bash "$F" 1 "$H/wd" "$H/build" "$H/del_pins_fail" verify_addon.txt
cp -p "$T/README.md" "$H/README.bak"; echo >> "$T/README.md"
neg tree_changed   bash "$F" 1 "$H/wd" "$H/build" "$H/del_tree_changed" verify_addon.txt
cp -p "$H/README.bak" "$T/README.md"
neg no_manifest    bash "$F" 77 "$H/wd" "$H/build" "$H/del_no_manifest" verify_addon.txt
neg log_slash      bash "$F" 1 "$H/wd" "$H/build" "$H/del_log_slash" ../x.txt
neg log_dot        bash "$F" 1 "$H/wd" "$H/build" "$H/del_log_dot" .x.txt
mkdir -p "$H/del_exists"; before=$(LOGH); out=$(bash "$F" 1 "$H/wd" "$H/build" "$H/del_exists" verify_addon.txt 2>&1); rc=$?
[ "$rc" != 0 ] && [ "$(LOGH)" = "$before" ] && [ -z "$(ls -A "$H/del_exists")" ]; ck $? "refused: deliver_exists (exit $rc)"
neg deliver_in_tree bash "$F" 1 "$H/wd" "$H/build" "$T/del_in_tree" verify_addon.txt
[ ! -e "$T/del_in_tree" ]; ck $? "no delivery folder made in the tree"
before=$(LOGH); out=$(bash "$F" 1 "$H/wd" "$H/build" "$T/logs/sub" verify_addon.txt 2>&1); rc=$?
[ "$rc" != 0 ] && [ "$(LOGH)" = "$before" ] && [ ! -e "$T/logs/sub" ]; ck $? "refused: deliver_in_logs (exit $rc)"
neg no_arg5        bash "$F" 1 "$H/wd" "$H/build" "$H/del_no_arg5"
# the good case: a run of 2026-11-14, finished today
out=$(bash "$F" 1 "$H/wd" "$H/build" "$H/deliver" verify_addon.txt 2>&1); rc=$?
ck $rc "a run that passed is finished (exit $rc: $(echo "$out" | grep -m1 'log written' | cut -c1-60))"
head -1 "$T/logs/verify_addon.txt" 2>/dev/null | grep -q '^# verify.sh of this tree (2026-11-14, run #1): a release run'
ck $? "the log's header names the run's date, 2026-11-14 (its time file's start), not the finish's ($(head -1 "$T/logs/verify_addon.txt" 2>/dev/null | cut -c1-50))"
! grep -q '^verify exit ' "$T/logs/verify_addon.txt" 2>/dev/null && grep -q '^== done: 0 failure(s), 0 skip(s)' "$T/logs/verify_addon.txt" 2>/dev/null
ck $? "the log holds the run's output, its exit line dropped"
python3 -I -B - "$H/deliver/mdj_project.zip" "$T" <<'PY'
import os, sys, zipfile
z = zipfile.ZipFile(sys.argv[1]); names = z.namelist(); tree = sys.argv[2]
bad = [x for x in names if not x.startswith("mdj/")]
leak = [x for x in names if "/.git/" in x or x.endswith(".pyc") or "__pycache__" in x]
want = set()
for dp, dn, fn in os.walk(tree):
    dn[:] = [d for d in dn if d != "__pycache__" and not (dp == tree and d == ".git")]
    for f in fn:
        if not f.endswith(".pyc"): want.add("mdj/" + os.path.relpath(os.path.join(dp, f), tree))
ok = not bad and not leak and set(names) == want and "mdj/verify.sh" in names and "mdj/logs/verify_addon.txt" in names
ok = ok and z.read("mdj/verify.sh") == open(os.path.join(tree, "verify.sh"), "rb").read() and z.testzip() is None
print(f"zip: {len(names)} entries, tops {sorted({x.split('/')[0] for x in names})}, {len(leak)} of .git/__pycache__/.pyc, "
      f"{len(want ^ set(names))} differing from the tree")
sys.exit(0 if ok else 1)
PY
ck $? "every zip entry under mdj/ (the tree's folder is tree_not_mdj), exactly the tree's files, no .git, __pycache__ or .pyc"
(cd "$H/deliver" && sha256sum -c --quiet SHA256SUMS && [ "$(wc -l < SHA256SUMS)" = 3 ]); ck $? "SHA256SUMS lists the two images and the zip, and checks"
# a run that crossed midnight
mk 12 ''; printf 'start 2026-11-14T23:50:00Z\nend 2026-11-15T00:31:12Z\n' > "$H/wd/time_run12.txt"
out=$(bash "$F" 12 "$H/wd" "$H/build" "$H/deliver12" verify_run12.txt 2>&1); rc=$?
head -1 "$T/logs/verify_run12.txt" 2>/dev/null | grep -q '^# verify.sh of this tree (2026-11-14 to 2026-11-15, run #12): '
ck $? "a run that ended the next day: the header names both days (exit $rc; $(head -1 "$T/logs/verify_run12.txt" 2>/dev/null | cut -c1-62))"
if [ $fails = 0 ]; then rm -rf "$H"; echo "FINISH TESTS PASSED: $n checks"; exit 0; fi
echo "FINISH TESTS FAILED: $fails of $n checks (left in $H)"; exit 1
