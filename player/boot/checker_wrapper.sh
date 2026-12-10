#!/bin/sh
# checker_wrapper.sh — installed as /usr/bin/cdmp_next_checker.sh in the MDJ player image (FINDINGS Addendum 42).
# inittab runs that file ONCE (`::once:/bin/sh /usr/bin/cdmp_next_checker.sh`) and nothing ever restarts it.
#
# It hands the boot to mdj_checker.sh, which never returns. If it does anyway — a shell error that ends that script (a
# parse error, a failed redirection on a special built-in), the file missing, a kill — the unit must still end up in
# the stock app, because the SHIFT+USB firmware updater lives inside it. So: stop any player that is left (every
# cdmp_drv device is single-open: the stock app cannot open /dev/keyb while a player holds it), then run the stock
# keep-alive loop, as the stock /usr/bin/cdmp_next_checker.sh has it (below; only its `==` is the portable `=`).
# Kept this small on purpose: it is the one piece of the boot that nothing else backs up. checker_test.sh runs it under
# the box's real BusyBox ash; the instrumentation image `sh -n`s it on the unit.
/bin/sh ${MDJ_CHECKER:-/usr/bin/mdj_checker.sh}
echo "[cdmp_next_checker] mdj_checker.sh ended (rc $?): stopping any player, then the stock keep-alive loop" >> ${MDJ_LOG:-/tmp/mdj_checker.log}
killall mdj_player mdj_player.override > /dev/null 2>&1
sleep 2
killall -9 mdj_player mdj_player.override > /dev/null 2>&1
first_start=1
while true
do
    if [ "`pidof -s cdmp_next`" ]
    then
    	sleep 1
    else
	if [ "$first_start" = "1" ]
	then
		first_start=0
	else
		echo "1" > program_was_reboot
	fi
        cdmp_next &
    fi
done
