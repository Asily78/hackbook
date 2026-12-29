#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The GPU draws only after it has proven itself: first a picture for a test, then the desktop, in the same start. Whatever goes
# wrong, the desktop is drawn without the GPU.
# A normal end of a start never counts against it, see own-end.sh.
# start: when the display is taken over. choose: before the desktop, as soon as Android gives out memory for pictures. test: Android runs and the test before did not pass. ok: it ran for a while with the GPU
D=/metadata/own-gpu; T="/vendor/bin/own-gpu-test /vendor/lib64/hw/vulkan.aurora.so"; now=$(cat /vendor/etc/own/gpu-id)
say() { echo "<4>hackbook: graphics: $*" > /dev/kmsg; }
node() { for d in /sys/class/drm/renderD*/device/driver; do case "$(readlink $d)" in *aurora*|*agx*) return 0;; esac; done; return 1; }
count() { read n 2>/dev/null < $D/tries || n=0; echo ${n:-0}; }
mkdir -p $D; chmod 700 $D
try() {	# The test picture. A Mac that stops here counts, and is not asked a third time
	read n 2>/dev/null < $D/tests || n=0
	[ ${n:-0} -ge 2 ] && { say "left out, the test stopped the Mac before"; return 1; }
	echo $((${n:-0} + 1)) > $D/tests; sync; from=$(cut -d' ' -f1 /proc/uptime)
	timeout -s KILL $1 $T > $D/log 2>&1; r=$?
	grep -E "^name|WRONG|right$|^[a-z ]*: -|^load" $D/log | sort -u | while read l; do say "$l"; done
	rm -f $D/tests; sync; say "the test ended with $r, from $from to $(cut -d' ' -f1 /proc/uptime) seconds"
	[ $r = 0 ] || return 1
	rm -f $D/tries; : > $D/good; sync
}
[ "$(cat $D/id 2>/dev/null)" = "$now" ] || { rm -f $D/good $D/tries $D/tests; echo "$now" > $D/id; }	# Another driver, another trial
[ "$(cat $D/way 2>/dev/null)" = 2 ] || { rm -f $D/tries $D/tests; echo 2 > $D/way; }	# Before, a quick restart counted as a stop
case $1 in
start)
	# A display driver that takes over from the start firmware does it now, before anything draws. See trial() in init.c
	for i in $(seq 1 40); do dmesg | grep -qE "hackbook: (loading: [^d]|early drivers done|no room to)" && break; sleep 0.2; done
	d=off; dmesg | grep -q "hackbook: display: loaded" && d=on; dmesg | grep -q "hackbook: display: loaded, waits" && d=ask
	setprop vendor.own.display $d
	m=off; dmesg | grep -q "hackbook: monitors: loaded" && m=on; dmesg | grep -q "hackbook: monitors: loaded, waits" && m=ask
	setprop vendor.own.monitors $m
	if [ $d != off ]; then
		for i in $(seq 1 40); do ls -d /sys/class/drm/card*-eDP* > /dev/null 2>&1 && break; sleep 0.2; done
		# Google's composer looks for the panel's light once, when it starts
		for i in $(seq 1 25); do [ -n "$(ls /sys/class/backlight)" ] && break; sleep 0.2; done
		say "screens: $(cd /sys/class/drm; echo card*-*), light: $(ls /sys/class/backlight | tr '\n' ' ')"
	fi
	for h in /proc/device-tree/chosen/aurora,dcp*handoff; do [ -e "$h" ] && say "display: ${h##*,} $(tr -d '\0' < $h)"; done
	;;
choose)
	v=pastel
	if [ ! -e $D/good ]; then
		for i in $(seq 1 40); do node && break; sleep 0.2; done
		if node; then start vendor.graphics.allocator; try 15; else say "the GPU did not show up"; fi
	fi
	if [ -e $D/good ] && [ $(count) -lt 2 ]; then
		echo $(($(count) + 1)) > $D/tries; sync
		for i in $(seq 1 40); do node && break; sleep 0.2; done
		if node; then v=aurora; else rm -f $D/tries; say "the GPU did not show up"; fi
	elif [ -e $D/good ]; then
		say "left out, two starts with it did not last. The next start tries it again"; echo 1 > $D/tries; sync
	fi
	say "drawing with $v"
	setprop ro.hardware.vulkan $v
	;;
test)
	[ -e $D/good ] && exit
	node || { say "no GPU driver"; exit; }
	try 40 && say "the next start draws with the GPU"
	;;
ok)
	[ "$(getprop ro.hardware.vulkan)" = aurora ] && rm -f $D/tries && say "it lasted"
	;;
esac
