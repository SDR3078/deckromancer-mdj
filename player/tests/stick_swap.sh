#!/bin/bash
# stick_swap.sh PLAYER STICK MODE OUT [ANLZ_DIR [OTHER_DIR]] — a cue write-back session (the host sim, --save-cues) on the stick
# copy STICK, laid out like the USB stick, whose files change at one point of the session: as when the stick is swapped, or a
# file goes bad, while an edit is pending (Addendum 58 review findings F7, F14, G3). The sim reads its script from a FIFO: the
# first part is fed, the change is made once the player's log shows that point was reached, then the rest is fed.
# ANLZ_DIR (relative to STICK): the loaded track's ANLZ folder, by default track A's (row 134, PIONEER/USBANLZ/P000/00000D32);
# OTHER_DIR: another track's (by default PIONEER/USBANLZ/P02B/00007487).
# MODE, and when the change is made:
#   other       the stick out (after USB 0): the track's DAT and EXT become the other track's (another stick, the same path)
#   absent      the stick out: the track's DAT and EXT are deleted
#   appear      the stick out: the track's DAT and EXT appear (they are moved away before the session: none at the load)
#   unreadable  after the LOAD, no pull: the track's DAT becomes empty, which cannot be read
#   same        the stick out: nothing changes (the control: the edit is written once the stick is back)
#   revert      the write is made before the pull, and its read-only remount fails (run it with MDJ_SIM_ROFAIL=1); the stick out:
#               the track's DAT and EXT are put back as they were at the load — a stick that did not keep the write (review
#               finding F15); the retry is due after the stick is back
# The session: LOAD 134, a memory cue at 30 s (at 800 ms), USB 0 at 1200, the change, USB 1 at 1700, a point at 4000 (past the
# 1.5 s debounce, so the write is due there, before the unload), END at 6000 (unreadable: no USB events; revert: a point at 2500,
# the write; USB 0 at 3000, the change, USB 1 at 3500, a point at 8000, the retry 5 s after the write; END at 9000). In OUT:
# log.txt (the player's stderr), before.sum (sha256 of every file under STICK/PIONEER right after the change), after.sum (the
# same at the end).
# Exit: the player's exit code; 3 = the point was not reached within 60 s (the player is stopped).
set -u
P=$1; S=$2; MODE=$3; O=$4; A=${5:-PIONEER/USBANLZ/P000/00000D32}; B=${6:-PIONEER/USBANLZ/P02B/00007487}
case $MODE in other|absent|appear|unreadable|same|revert) ;; *) echo "stick_swap.sh: unknown mode $MODE" >&2; exit 2;; esac
rm -rf "$O"; mkdir -p "$O" || exit 2; F="$O/script.fifo"; mkfifo "$F" || exit 2
sums(){ (cd "$S" && find PIONEER -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum) > "$1"; }
if [ "$MODE" = appear ]; then mkdir -p "$O/away" && mv "$S/$A/ANLZ0000.DAT" "$S/$A/ANLZ0000.EXT" "$O/away/" || exit 2; fi
if [ "$MODE" = revert ]; then mkdir -p "$O/orig" && cp "$S/$A/ANLZ0000.DAT" "$S/$A/ANLZ0000.EXT" "$O/orig/" || exit 2; fi
exec 3<> "$F"                                         # (read-write: the open does not wait for the player)
timeout 120 "$P" --sim "$O/sim.raw" "$F" --shots "$O" --save-cues --stick "$S" > "$O/log.txt" 2>&1 &
pid=$!
reached(){ for _ in $(seq 600); do grep -q -- "$1" "$O/log.txt" && return 0; kill -0 $pid 2>/dev/null || return 1; sleep 0.1; done; return 1; }
stop(){ echo "stick_swap.sh: the player never logged '$1'" >&2; kill $pid 2>/dev/null; exec 3>&-; wait $pid; exit 3; }
printf '0 LOAD 134\n500 SEEK 30000\n600 CUE_DOWN\n700 CUE_UP\n' >&3
if [ "$MODE" = unreadable ]; then
  reached '^sim: LOAD 134 -> .*: ok$' || stop 'sim: LOAD 134 -> ...: ok'
  : > "$S/$A/ANLZ0000.DAT"; sums "$O/before.sum"
  printf '800 MEM\n4000 TRACE\n6000 END\n' >&3
elif [ "$MODE" = revert ]; then
  printf '800 MEM\n2500 TRACE\n3000 USB 0\n' >&3
  reached '^sim: USB 0 -> removed' || stop 'sim: USB 0 -> removed'
  cp "$O/orig/ANLZ0000.DAT" "$O/orig/ANLZ0000.EXT" "$S/$A/" || stop '(the copy failed)'; sums "$O/before.sum"
  printf '3500 USB 1\n8000 TRACE\n9000 END\n' >&3
else
  printf '800 MEM\n1200 USB 0\n' >&3
  reached '^sim: USB 0 -> removed' || stop 'sim: USB 0 -> removed'
  case $MODE in
    other)  cp "$S/$B/ANLZ0000.DAT" "$S/$A/ANLZ0000.DAT" && cp "$S/$B/ANLZ0000.EXT" "$S/$A/ANLZ0000.EXT" || stop '(the swap failed)';;
    absent) rm -f "$S/$A/ANLZ0000.DAT" "$S/$A/ANLZ0000.EXT";;
    appear) cp "$O/away/ANLZ0000.DAT" "$O/away/ANLZ0000.EXT" "$S/$A/" || stop '(the copy failed)';;
    same)   ;;
  esac
  sums "$O/before.sum"
  printf '1700 USB 1\n4000 TRACE\n6000 END\n' >&3
fi
exec 3>&-
wait $pid; rc=$?
sums "$O/after.sum"; exit $rc
