#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Lets the Mac sleep when the screen is off, and only then. What is on the disk before it sleeps is taken back when it
# wakes up; when that did not happen twice, the Mac stays awake with a dark screen from then on.
# Light sleep: the chips rest. Deep sleep: nearly everything is off, like in macOS. That one needs the real display driver, or the
# screen stays dark for good, and a light sleep that went well before. When the Mac does not come back from it once, it stays with light.
D=/metadata/own-sleep; L=own-sleep
say() { echo "<4>hackbook: sleep: $*" > /dev/kmsg; }
screen() { for s in /sys/class/drm/card*-*/dpms; do read v < $s; [ "$v" = On ] && return 0; done; return 1; }
stat() { cat /sys/power/suspend_stats/$1 2>/dev/null || echo 0; }
echo $L > /sys/power/wake_lock
mkdir -p $D; chmod 700 $D
id=$(uname -v | md5sum | cut -c1-12)
[ "$(cat $D/id 2>/dev/null)" = "$id" ] || { rm -f $D/lost $D/asleep $D/light $D/nodeep; echo $id > $D/id; }
read lost 2>/dev/null < $D/lost || lost=0
if [ -e $D/asleep ]; then
	if [ "$(cat $D/asleep)" = deep ]; then : > $D/nodeep; say "it did not wake up from deep sleep, only light sleep from now on"
	else lost=$((lost + 1)); echo $lost > $D/lost; say "it did not wake up last time ($lost)"; fi
	rm -f $D/asleep
fi
sync
[ $lost -ge 2 ] && { say "left out"; while :; do sleep 86400; done; }
level() { echo $1 > /sys/power/mem_sleep; how=$2; }
why() {	# What deep sleep still waits for
	grep -q deep /sys/power/mem_sleep || { echo "the kernel does not offer it"; return; }
	[ "$(getprop vendor.own.display)" = on ] || { echo "the display driver is not on"; return; }
	[ -d /sys/module/apple_sep ] || { echo "no Secure Enclave driver"; return; }
	[ -e $D/nodeep ] && { echo "it did not wake up from it before"; return; }
	[ -e $D/light ] || echo "light sleep comes first"
}
level s2idle light; w=$(why); say "deep sleep: ${w:-ready}"
awake=1; slept=$(stat success); failed=$(stat fail)
while sleep 2; do
	if screen; then
		[ $awake = 1 ] && continue
		echo $L > /sys/power/wake_lock; awake=1; rm -f $D/asleep
		n=$(stat success); f=$(stat fail)
		say "back from $how sleep, slept $((n - slept)) times, $((f - failed)) attempts failed $([ $f != $failed ] && echo "($(stat last_failed_dev) $(stat last_failed_step))")"
		[ $n != $slept ] && { rm -f $D/lost; : > $D/light; }
		slept=$n; failed=$f
	elif [ $awake = 1 ]; then
		if [ -z "$(why)" ] && [ ${refused:-0} = 0 ]; then level deep deep; else level s2idle light; fi
		echo $how > $D/asleep; sync; awake=0
		echo $L > /sys/power/wake_unlock
	elif [ $how = deep ] && [ $(stat success) = $slept ] && [ $(($(stat fail) - failed)) -ge 3 ]; then
		# The kernel says no before anything is off. Light sleep then, until the next start
		say "deep sleep was refused ($(stat last_failed_dev) $(stat last_failed_step)): $(dmesg | grep -i "apple.sleep.*refus" | tail -1 | cut -c1-150)"
		refused=1; level s2idle light; echo light > $D/asleep; sync
	fi
done
