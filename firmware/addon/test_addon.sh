#!/bin/bash
# test_addon.sh — the v3 add-on rc.local block (firmware/addon/mdj_addon.sh), run as the box runs it: the stock rootfs
# in a chroot, the box's own BusyBox 1.15 ash (ARM, qemu-user + binfmt_misc), `rc.local start` exactly as rcS calls it.
# The block's whole job is to background /usr/bin/mdj_checker.sh in add-on mode without holding up the boot; the checker's
# own behaviour (observe vs MDJ_PLAYER takeover) is covered by player/tests/checker_test.sh. So here we prove: the
# static rules hold, the block parses under the box ash, and `rc.local start` returns AT ONCE having launched the checker
# exactly once with MDJ_FROM_RCLOCAL=1, cwd /, stdio detached; `rc.local stop` launches nothing.
#   usage: test_addon.sh STOCK_ROOT MEMBERS_DIR WORKDIR
#     STOCK_ROOT: firmware/extract_rootfs.sh of the stock image; MEMBERS_DIR: the add-on image's members
#     (firmware/gci_members.py IMAGE --extract DIR ...): etc/rc.d/rc.local and usr/bin/*. verify.sh section 4.
set -u
STOCK_ROOT=$(readlink -f "$1"); MEM=$(readlink -f "$2"); W=$(readlink -f "$3")
HERE=$(dirname "$(readlink -f "$0")")
mkdir -p "$W"; PASS=0; FAIL=0
ok(){ echo "  ok   $*"; PASS=$((PASS+1)); }
bad(){ echo "  FAIL $*"; FAIL=$((FAIL+1)); }
check(){ if eval "$1"; then ok "$2"; else bad "$2"; fi; }

echo "== static rules on the add-on block (the shipped rc.local)"
RL="$MEM/etc/rc.d/rc.local"
python3 "$HERE/static_rules_addon.py" "$RL" "$STOCK_ROOT/etc/rc.d/rc.local" > "$W/static.out" 2>&1; SR=$?
sed 's/^/     /' "$W/static.out"
check '[ "$SR" = 0 ]' 'the add-on rc.local passes static_rules_addon.py (canonical dispatcher, no NAND/kobs/regutil/kill/write)'
python3 "$HERE/static_rules_addon.py" --selftest "$RL" "$STOCK_ROOT/etc/rc.d/rc.local" > "$W/self.out" 2>&1
check 'grep -q "STATIC RULES (ADD-ON) SELFTEST PASSED" "$W/self.out"' 'static_rules_addon.py selftest: every mutation caught'

echo "== the block parses under the box's own ash (sh -n of the whole rc.local)"
R=$W/syn; rm -rf "$R"; cp -a "$STOCK_ROOT" "$R"; cp -p "$RL" "$R/etc/rc.d/rc.local"
check 'chroot "$R" /bin/sh -n /etc/rc.d/rc.local' 'the whole rc.local parses under the box'"'"'s own ash'

# a chroot with the shipped rc.local and a STUB checker that records how it was launched, then exits
mkroot(){ local Rt=$1; rm -rf "$Rt"; cp -a "$STOCK_ROOT" "$Rt"
  cp -p "$RL" "$Rt/etc/rc.d/rc.local"
  mkdir -p "$Rt/dev"; rm -f "$Rt/dev/null"; mknod -m 666 "$Rt/dev/null" c 1 3
  # the stub checker: record env/argv/cwd/stdin, then exit (the real checker is tested elsewhere)
  cat > "$Rt/usr/bin/mdj_checker.sh" <<'EOF'
echo "FROM_RCLOCAL=${MDJ_FROM_RCLOCAL:-unset}" >> /addon_rec
echo "CWD=$(pwd)" >> /addon_rec
if [ -c /dev/stdin ] || { : < /dev/null; }; then :; fi
# stdin detached? read must see EOF immediately (stdin is /dev/null)
if head -c1 </dev/stdin 2>/dev/null | grep -q .; then echo "STDIN=open" >> /addon_rec; else echo "STDIN=eof" >> /addon_rec; fi
echo "RAN" >> /addon_rec
EOF
  chmod 755 "$Rt/usr/bin/mdj_checker.sh"; : > "$Rt/addon_rec"
}

echo "== rc.local start: returns at once, backgrounds the checker once, in add-on mode, detached"
R=$W/start; mkroot "$R"
t0=$(date +%s.%N)
chroot "$R" /bin/sh /etc/rc.d/rc.local start < /dev/null > /dev/null 2>&1
t1=$(date +%s.%N); dt=$(echo "$t1 - $t0" | bc)
check '[ "$(echo "$dt < 3" | bc)" = 1 ]' "rc.local start returns at once (${dt}s): the boot is never held up"
# give the backgrounded checker a moment to write its record
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q RAN "$R/addon_rec" 2>/dev/null && break; sleep 0.3; done
check 'grep -q "FROM_RCLOCAL=1" "$R/addon_rec"' 'the checker was launched with MDJ_FROM_RCLOCAL=1 (add-on mode)'
check '[ "$(grep -c RAN "$R/addon_rec")" = 1 ]' 'the checker was launched exactly once'
check 'grep -q "CWD=/" "$R/addon_rec"' 'the checker ran with cwd / (where the stock loop expects it)'
check 'grep -q "STDIN=eof" "$R/addon_rec"' 'the checker ran with stdin detached (/dev/null)'

echo "== rc.local stop (shutdown): launches nothing"
R=$W/stop; mkroot "$R"
chroot "$R" /bin/sh /etc/rc.d/rc.local stop < /dev/null > /dev/null 2>&1; sleep 1
check '[ ! -s "$R/addon_rec" ]' 'rc.local stop starts no checker (the block runs only for start)'

echo
echo "$PASS passed, $FAIL failed"
[ "$FAIL" = 0 ]
