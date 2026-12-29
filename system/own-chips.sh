#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Tries the video decoder and the Neural Engine once with work that macOS has done before. Runs again only when the drivers
# are new; what stopped the Mac twice is left out.
D=/metadata/own-chips
say() { echo "<4>hackbook: $*" > /dev/kmsg; }
mkdir -p $D; chmod 700 $D
id="$(uname -v) $(cat /vendor/bin/own-chips /vendor/bin/own-neural /vendor/etc/own/neural.bin 2>/dev/null | md5sum | cut -c1-12)"
[ "$(cat $D/id 2>/dev/null)" = "$id" ] || { rm -f $D/video* $D/neural* $D/apps*; echo "$id" > $D/id; }
echo own-chips > /sys/power/wake_lock	# No sleep in between
for p in video:clip neural:neural; do
	n=${p%:*}; f=/vendor/etc/own/${p#*:}.bin
	[ -e $f ] || continue
	[ -e $D/$n.good ] && { say "$n: worked before: $(cat $D/$n.good)"; continue; }
	read t 2>/dev/null < $D/$n.tries || t=0
	[ ${t:-0} -ge 2 ] && { say "$n: left out, the test stopped the Mac before"; continue; }
	echo $((${t:-0} + 1)) > $D/$n.tries; sync
	if timeout 90 /vendor/bin/own-chips $n $f > $D/$n.log 2>&1; then tail -1 $D/$n.log | sed 's/.*: works/works/' > $D/$n.good; else say "$n: the test ended with $?"; fi
	rm -f $D/$n.tries; sync
done
echo own-chips > /sys/power/wake_unlock
setprop vendor.own.chips done	# own-neural waits for this
