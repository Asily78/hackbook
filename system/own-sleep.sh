#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Lets the Mac sleep when the screen is off, and only then. What is on the disk before it sleeps is taken back when it
# wakes up; when that did not happen twice, the Mac stays awake with a dark screen from then on.
# Always the light sleep, in which the chips rest. In deep sleep nearly everything is off, and this Mac did not come back from it.
D=/metadata/own-sleep; L=own-sleep
say() { echo "<4>hackbook: sleep: $*" > /dev/kmsg; }
screen() { for s in /sys/class/drm/card*-*/dpms; do read v < $s; [ "$v" = On ] && return 0; done; return 1; }
stat() { cat /sys/power/suspend_stats/$1 2>/dev/null || echo 0; }
echo $L > /sys/power/wake_lock
mkdir -p $D; chmod 700 $D
id=$(uname -v | md5sum | cut -c1-12)
[ "$(cat $D/id 2>/dev/null)" = "$id" ] || { rm -f $D/lost $D/asleep; echo $id > $D/id; }
read lost 2>/dev/null < $D/lost || lost=0
if [ -e $D/asleep ]; then
	# Left by a version that tried deep sleep: that says nothing about the light one
	if [ "$(cat $D/asleep)" != deep ]; then lost=$((lost + 1)); echo $lost > $D/lost; say "it did not wake up last time ($lost)"; fi
	rm -f $D/asleep
fi
rm -f $D/light $D/nodeep
sync
[ $lost -ge 2 ] && { say "left out"; while :; do sleep 86400; done; }
echo s2idle > /sys/power/mem_sleep; say "light sleep: $(cat /sys/power/mem_sleep)"
awake=1; slept=$(stat success); failed=$(stat fail)
while sleep 2; do
	if screen; then
		[ $awake = 1 ] && continue
		echo $L > /sys/power/wake_lock; awake=1; rm -f $D/asleep
		n=$(stat success); f=$(stat fail)
		say "back from sleep, slept $((n - slept)) times, $((f - failed)) attempts failed $([ $f != $failed ] && echo "($(stat last_failed_dev) $(stat last_failed_step))")"
		[ $n != $slept ] && rm -f $D/lost
		slept=$n; failed=$f
	elif [ $awake = 1 ]; then
		echo light > $D/asleep; sync; awake=0
		echo $L > /sys/power/wake_unlock
	fi
done
