#!/usr/bin/env bash
# finish_release.sh — after a release run that passed: checks the run's output (exit 0, no FAIL and no skip line, a PASS
# line for every check of this tree's verify.sh by its name, so that none was cut out; both
# images byte-identical to their pins), checks the images in BUILD_DIR hash to those pins, checks the tree is still exactly
# what the run saw (release/manifest.sh), then writes the run's output into logs/ under a header naming its inputs and the
# run's own date (from WORK_DIR/time_run<N>.txt, which release_run.sh writes: the day it started, and the day it ended if
# another), zips the project, always under one top folder mdj/ whatever the tree's folder is called (HANDOVER.md §5 unzips it
# there), and assembles the delivery folder: both images, the project zip and SHA256SUMS. Since release A59 (DECISIONS Q68
# (2), (3); FINDINGS Addendum 82 §16) — the zip's folder was the tree's, and the date the finish's. release/finish_test.sh
# tests it.
#   release/finish_release.sh RUN_NO WORK_DIR BUILD_DIR DELIVER_DIR LOG_NAME
# WORK_DIR: where release/release_run.sh wrote the run; BUILD_DIR: release/build_images.sh's output for this same tree;
# DELIVER_DIR must not exist. LOG_NAME is the file in logs/ the run is written to: verify_addon.txt for the run that clears
# a release's images (it replaces the previous release's), its own name for any other run (verify_repro.txt, say) — never
# the clearing log's name for a run that clears nothing.
set -euo pipefail
export PYTHONDONTWRITEBYTECODE=1
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"
N="${1:?usage: finish_release.sh RUN_NO WORK_DIR BUILD_DIR DELIVER_DIR LOG_NAME}"
WD="$(cd "${2:?WORK_DIR}" && pwd)"; B="$(cd "${3:?BUILD_DIR}" && pwd)"; D="${4:?DELIVER_DIR}"
LOG="${5:?LOG_NAME: verify_addon.txt for the clearing run of a release, its own name for any other}"
case "$LOG" in */*|.*|"") echo "LOG_NAME is a plain file name in logs/"; exit 1;; esac
[ -e "$D" ] && { echo "$D exists: give a new directory"; exit 1; }
D="$(realpath -m "$D")"; case "$D/" in "$ROOT"/*) echo "DELIVER_DIR must be outside the tree"; exit 1;; esac
RUN="$WD/verify_run$N.txt"; EXP_MANIFEST="$(cat "$WD/manifest_before_run$N.txt")"; TIMES="$WD/time_run$N.txt"
V2=$(sed -n 's/^V2_SHA=\([0-9a-f]\{64\}\).*/\1/p' "$ROOT/verify.sh"); V3=$(sed -n 's/^V3_SHA=\([0-9a-f]\{64\}\).*/\1/p' "$ROOT/verify.sh")
bad(){ echo "NOT FINISHED: $*"; exit 1; }
grep -q '^verify exit 0$' "$RUN" || bad "verify.sh did not exit 0"
# the run's date, for the log's header: release_run.sh's "start %FT%TZ" and "end %FT%TZ" lines
[ -f "$TIMES" ] || bad "$TIMES is missing (release/release_run.sh writes the run's start and end there)"
RSTART=$(sed -n 's/^start \([0-9]\{4\}-[0-9]\{2\}-[0-9]\{2\}\)T[0-9]\{2\}:[0-9]\{2\}:[0-9]\{2\}Z$/\1/p' "$TIMES")
REND=$(sed -n 's/^end \([0-9]\{4\}-[0-9]\{2\}-[0-9]\{2\}\)T[0-9]\{2\}:[0-9]\{2\}:[0-9]\{2\}Z$/\1/p' "$TIMES")
[ "$(printf '%s\n' "$RSTART" | grep -c .)" = 1 ] && [ "$(printf '%s\n' "$REND" | grep -c .)" = 1 ] \
  || bad "$TIMES does not hold one start and one end line (release/release_run.sh's)"
RDATE="$RSTART"; [ "$REND" = "$RSTART" ] || RDATE="$RSTART to $REND"
! grep -q '^  FAIL' "$RUN" || bad "the run has FAIL lines"
! grep -q '^  skip' "$RUN" || bad "the run skipped a leg (a release run of an image with the player may skip none)"
grep -q '^== done: 0 failure(s), 0 skip(s)' "$RUN" || bad "the run's last line is not 0 failures, 0 skips"
python3 -I -B "$ROOT/tools/gate_checks.py" --log "$RUN" || bad "the run's output does not hold the PASS line of every check (above)"
grep -q "^  PASS  .*BYTE-IDENTICAL to the released mdj_instrument_v2.gci (sha256 ${V2:0:8}" "$RUN" || bad "v2 not byte-identical to V2_SHA"
grep -q "^  PASS  .*BYTE-IDENTICAL to the recorded mdj_addon.gci (sha256 ${V3:0:8}" "$RUN" || bad "add-on not byte-identical to V3_SHA"
[ "$(sha256sum "$B/mdj_instrument_v2.gci" | cut -c1-64)" = "$V2" ] || bad "$B/mdj_instrument_v2.gci is not the pinned v2"
[ "$(sha256sum "$B/mdj_addon.gci" | cut -c1-64)" = "$V3" ] || bad "$B/mdj_addon.gci is not the pinned add-on"
python3 -I -B "$ROOT/release/check_pins.py" "$ROOT" || bad "the docs don't all name the pinned images (release/check_pins.py)"
MAN="$(bash "$ROOT/release/manifest.sh" "$ROOT")"
[ "$MAN" = "$EXP_MANIFEST" ] || bad "the tree changed since the run started (manifest $MAN, the run saw $EXP_MANIFEST): run again"
NPASS=$(grep -c '^  PASS' "$RUN")
{ cat <<HDR
# verify.sh of this tree ($RDATE, run #$N): a release run with every leg required — no MDJ_DEV, MDJ_CLEAR=player,
# MDJ_REAL with the real tracks and prolink/ (Deep Symmetry's dysentery captures, EPL-1.0, not shipped), as root.
# Inputs: Gemini's stock cdmpnext_update_6.10.gci (d0983e3f...), the export.pdb and track A's ANLZ0000.EXT/.DAT
# (release/inputs/private.sha256); the stock rootfs unpacked by the run itself. $NPASS PASS, 0 FAIL, 0 skip.
# Images rebuilt byte for byte: mdj_instrument_v2.gci ${V2:0:8}..., mdj_addon.gci ${V3:0:8}... (docs/RELEASES.md).
# Tree manifest before and after the run (release/manifest.sh; logs/ and .git excluded): sha256 $MAN.
HDR
  grep -v '^verify exit ' "$RUN"; } > "$ROOT/logs/$LOG"
echo "log written: logs/$LOG ($NPASS PASS)"
mkdir -p "$D"
python3 -I -B - "$ROOT" "$D/mdj_project.zip" <<'PY'
# the project as one zip: sorted, no .git, __pycache__ or .pyc, unix modes kept (the scripts stay executable), every entry
# under mdj/ whatever the tree's folder is called (DECISIONS Q68 (2): HANDOVER.md §5's setup unzips it to mdj/)
import os, sys, zipfile
root, out = sys.argv[1], sys.argv[2]
top = "mdj"; n = 0
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for dp, dns, fns in os.walk(root):
        dns[:] = sorted(d for d in dns if d != "__pycache__" and not (dp == root and d == ".git"))
        for fn in sorted(fns):
            if fn.endswith(".pyc") or (dp == root and fn == ".git"): continue
            p = os.path.join(dp, fn); arc = os.path.join(top, os.path.relpath(p, root))
            zi = zipfile.ZipInfo.from_file(p, arc); zi.compress_type = zipfile.ZIP_DEFLATED
            with open(p, "rb") as f: z.writestr(zi, f.read())
            n += 1
print(f"zip: {n} files")
PY
cp "$B/mdj_addon.gci" "$B/mdj_instrument_v2.gci" "$D/"
(cd "$D" && sha256sum mdj_addon.gci mdj_instrument_v2.gci mdj_project.zip > SHA256SUMS && cat SHA256SUMS)
