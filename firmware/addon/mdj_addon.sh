

# ======================= MDJ add-on v3 (FINDINGS Addendum 50) =======================
# Appended to the stock rc.local; every line above this block is stock, byte for byte (SAFETY A1/A5). This is the ONLY
# boot-path change in the add-on image: inittab, rcS, the stock keep-alive /usr/bin/cdmp_next_checker.sh, cdmp_next,
# the kernel, BusyBox, kobs-ng and the driver are all byte-identical to stock. So a power-cycle with NO stick is a
# stock unit; everything this add-on does is gated on a marker in the root of an inserted stick.
#
# What it does: nothing but hand the boot-time decision to /usr/bin/mdj_checker.sh in add-on mode (MDJ_FROM_RCLOCAL=1),
# backgrounded as a child of init with stdio detached, so it can NEVER hold up the boot (rcS runs rc.local as a child;
# this subshell returns at once). In that mode the checker (the same script the player image uses, and the one v2's
# on-box dry run validates) peeks the stick READ-ONLY and:
#   * MDJ_PLAYER marker present (and no MDJ_STOCK) -> stops the stock keep-alive and runs our player, with the full
#     watchdog / give-up chain ending in the stock app; recover from any wedge by pulling the stick and power-cycling;
#   * otherwise -> starts the opt-in LAN debug daemon (only if MDJ_NET) and the read-only report, then steps aside so
#     the stock app starts as normal. The unit is a stock unit with our debug helpers alongside.
# This block runs no NAND tool, no kobs-ng, no regutil, writes nothing, and signals nothing: it only backgrounds the
# checker. firmware/addon/static_rules_addon.py pins exactly that; firmware/addon/test_addon.sh runs it on the box's
# BusyBox in a chroot; the checker's own behaviour is covered by player/tests/checker_test.sh and brick_audit.py.
if [ "x$1" = "xstart" ] || [ "x$1" = "x" ]; then
(
  cd /
  PATH=/bin:/sbin:/usr/bin:/usr/sbin
  MDJ_FROM_RCLOCAL=1 /bin/sh /usr/bin/mdj_checker.sh
) < /dev/null > /dev/null 2>&1 &
fi
