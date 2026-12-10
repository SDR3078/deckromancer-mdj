#!/usr/bin/env bash
# release_run.sh — one release run of verify.sh (docs/SAFETY.md G1) with every leg required: no MDJ_DEV, MDJ_CLEAR=player,
# MDJ_REAL with the real tracks and prolink/ (the Pro DJ Link captures). Run it as root: the logger test chroots into the
# stock rootfs and the network legs make namespaces. About 70 minutes on two cores since release A59 (A58's was 41; A59's 414
# chk legs: test player 6d's development run on the gate VM took 66; the run's own time_run<N>.txt has each run's figure). Don't
# change the tree while it runs.
#   sudo release/release_run.sh RUN_NO WORK_DIR STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT MDJ_REAL_DIR
# The four inputs are those of verify.sh: Gemini's stock 6.10 file, the export.pdb and track A's analysis (the export's row
# 134: 1791413882611_ANLZ0000.EXT/.DAT); MDJ_REAL_DIR is what player/tests/real_dir.py lays out (HANDOVER.md §5).
# Before it starts, every input is checked against release/inputs/*.sha256 by name and content: the four arguments, and
# MDJ_REAL file for file, prolink/ included (verify.sh counts the captures' datagrams: one capture more fails the run).
# Run it on an otherwise idle machine, with nothing else making network namespaces: the Pro DJ Link legs are timed.
# Writes WORK_DIR/verify_run<N>.txt (verify.sh's output; the last line is "verify exit <code>"),
# WORK_DIR/manifest_before_run<N>.txt (release/manifest.sh) and WORK_DIR/time_run<N>.txt. Exit code = verify.sh's.
# Next: release/finish_release.sh checks the result and writes the log into logs/.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)"
N="${1:?usage: release_run.sh RUN_NO WORK_DIR STOCK.gci EXPORT.pdb ANLZ.EXT ANLZ.DAT MDJ_REAL_DIR}"
WD="${2:?WORK_DIR}"; STOCK="$(readlink -f "${3:?STOCK.gci}")"; PDB="$(readlink -f "${4:?EXPORT.pdb}")"
EXT="$(readlink -f "${5:?ANLZ.EXT}")"; DAT="$(readlink -f "${6:?ANLZ.DAT}")"; MREAL="$(readlink -f "${7:?MDJ_REAL_DIR}")"
[ "$(id -u)" = 0 ] || { echo "run as root (chroot, network namespaces)"; exit 1; }
WD="$(realpath -m "$WD")"
case "$WD/" in "$ROOT"/*) echo "WORK_DIR must be outside the tree"; exit 1;; esac
[ -e "$WD/verify_run$N.txt" ] && { echo "$WD/verify_run$N.txt exists: runs are numbered, take the next number"; exit 1; }
for f in stick/PIONEER/rekordbox/export.pdb prolink/LICENSE.dysentery; do
  [ -e "$MREAL/$f" ] || { echo "$MREAL/$f missing: lay MDJ_REAL out with player/tests/real_dir.py ... --prolink DYSENTERY"; exit 1; }
done
# the three tracks, found by what they are (player/tests/real_tracks.py: no track is named here, DECISIONS Q85)
python3 -I -B "$ROOT/player/tests/real_tracks.py" "$MREAL" "$PDB" > /dev/null \
  || { echo "MDJ_REAL's three tracks not found (above): lay MDJ_REAL out with player/tests/real_dir.py ... --prolink DYSENTERY"; exit 1; }
# the inputs, by content: each of the four arguments against its own line of private.sha256; every file of MDJ_REAL
# against mdj_real.sha256 (what player/tests/real_dir.py lays out: the tracks, their analysis, the artwork, the stick) and
# prolink/ against prolink.sha256 — by name and content, and no file more than the lists name
IN="$ROOT/release/inputs"
python3 -I -B - "$IN" "$STOCK" "$PDB" "$EXT" "$DAT" "$MREAL" <<'PY' || exit 1
import hashlib, os, sys
inp, stock, pdb, ext, dat, mreal = sys.argv[1:]
def sums(f):
    out = {}
    for l in open(os.path.join(inp, f)):
        if l.strip(): s, n = l.rstrip("\n").split(None, 1); out[n] = s
    return out
def h(p):
    d = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""): d.update(b)
    return d.hexdigest()
priv = sums("private.sha256")
want = [(stock, priv["cdmpnext_update_6.10.gci"]), (pdb, priv["rekordbox_export/1791413841347_export.pdb"]),
        (ext, priv["rekordbox_export/1791413882611_ANLZ0000.EXT"]), (dat, priv["rekordbox_export/1791413882611_ANLZ0000.DAT"])]
bad = [p for p, s in want if not os.path.isfile(p) or h(p) != s]
listed = sums("mdj_real.sha256"); listed.update(sums("prolink.sha256"))
have = set()
for dp, dns, fns in os.walk(mreal):
    for fn in fns: have.add(os.path.relpath(os.path.join(dp, fn), mreal))
bad += [f"{n} (missing)" for n in sorted(set(listed) - have)] + [f"{n} (not in release/inputs)" for n in sorted(have - set(listed))]
bad += [n for n in sorted(set(listed) & have) if h(os.path.join(mreal, n)) != listed[n]]
if bad:
    print("inputs that are not the ones release/inputs/*.sha256 lists:"); print("\n".join("  " + b for b in bad)); sys.exit(1)
print(f"inputs: the four arguments and MDJ_REAL's {len(listed)} files (the captures included) are the listed ones")
PY
grep -qsx 'enabled' /proc/sys/fs/binfmt_misc/qemu-arm && grep -qs '^flags:.*F' /proc/sys/fs/binfmt_misc/qemu-arm \
  || { echo "qemu-arm is not registered and enabled with binfmt_misc (with the F flag): run setup.sh again — the logger test needs it"; exit 1; }
mkdir -p "$WD"
unset MDJ_DEV CK_BUSYBOX_ROOT
bash "$ROOT/release/manifest.sh" "$ROOT" > "$WD/manifest_before_run$N.txt" || exit 1
date -u +"start %FT%TZ" > "$WD/time_run$N.txt"
( cd "$ROOT" && MDJ_REAL="$MREAL" MDJ_CLEAR=player ./verify.sh "$STOCK" "$PDB" "$EXT" "$DAT" ) > "$WD/verify_run$N.txt" 2>&1
rc=$?
echo "verify exit $rc" >> "$WD/verify_run$N.txt"
date -u +"end %FT%TZ" >> "$WD/time_run$N.txt"
grep -E '^== done' "$WD/verify_run$N.txt"; echo "verify exit $rc  ($WD/verify_run$N.txt)"
exit $rc
