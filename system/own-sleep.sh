#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Lets the Mac sleep when the screen is off, and only then. What is on the disk before it sleeps is taken back when it
# wakes up; when that did not happen twice in a row, the Mac stays awake with a dark screen until the next start, which tries again.
# Light sleep, in which the chips rest, is the usual one. In deep sleep nearly everything is off. My Mac offers to try it: $D/deep is
# "try" until it has come back once, by a clock that wakes it, then "yes". A Mac that does not come back gets "failed" and light sleep.
D=/metadata/own-sleep; L=own-sleep; B=/sys/class/power_supply/macsmc-battery
say() { echo "<4>hackbook: sleep: $*" > /dev/kmsg; }
screen() { for s in /sys/class/drm/card*-*/dpms; do read v < $s; [ "$v" = On ] && return 0; done; return 1; }
stat() { cat /sys/power/suspend_stats/$1 2>/dev/null || echo 0; }
key() { input keyevent $1 > /dev/null 2>&1; }
echo $L > /sys/power/wake_lock
mkdir -p $D; chmod 700 $D
id=$(uname -v | md5sum | cut -c1-12)
[ "$(cat $D/id 2>/dev/null)" = "$id" ] || { rm -f $D/lost $D/asleep $D/deep; echo $id > $D/id; }
read lost 2>/dev/null < $D/lost || lost=0
case $lost in ''|*[!0-9]*) lost=0 ;; esac	# A broken file counts as nothing
if [ -e $D/asleep ]; then
	if [ "$(cat $D/asleep)" = deep ]; then echo failed > $D/deep; say "it did not come back from deep sleep"
		while read -r n; do say "before it: $n"; done 2>/dev/null < $D/note
	else lost=$((lost + 1)); echo $lost > $D/lost; say "it did not wake up last time ($lost)"; fi
	rm -f $D/asleep
fi
[ "$(cat $D/deep 2>/dev/null)" = try ] && rm -f $D/deep	# Asked for and never begun: not by surprise after a start
rm -f $D/light $D/nodeep $D/from $D/note
sync
[ $lost -ge 2 ] && { echo 1 > $D/lost; sync; say "left out for this start"; while :; do sleep 86400; done; }
# The driver of the Secure Enclave is only there with Touch ID. The kernel wants to see it before a deep sleep, so init.c loads it then
enclave() {
	[ -d /sys/module/apple_sep ] && return
	echo "add 00000000-0000-4000-8000-000000000003 HACKBOOK=0" > /sys/class/mem/null/uevent
	i=0; while [ ! -d /sys/module/apple_sep ] && [ $i -lt 40 ]; do sleep 0.5; i=$((i + 1)); done; sleep 3
}
deep() { cat $D/deep 2>/dev/null; }
can() { grep -q deep /sys/power/mem_sleep && [ "$(getprop vendor.own.display)" = on ] && [ -d /sys/module/apple_sep ]; }
level() { echo $1 > /sys/power/mem_sleep; how=$2; }
# The power domains that nothing uses, off before a deep sleep: the chip waits for them. What stays on is kept for the next start's log
idle() {
	o=/sys/module/apple_sleep/parameters/idle_off; [ -e $o ] || return
	echo 1 > $o; dmesg | grep "genpd: .*\(stays\|were\) on" | tail -40 | cut -c1-120 > $D/note; sync
}
charge() { cat $B/charge_now 2>/dev/null || echo 0; }
begin() { rm -f $D/from; [ "$(cat $B/status 2>/dev/null)" = Discharging ] && echo "$(date +%s) $(charge)" > $D/from; }
# What the sleep has cost, for My Mac: seconds, tenths of a percent, how. Only from ten minutes on, and never with a charger
end() {
	read t c 2>/dev/null < $D/from || return
	rm -f $D/from; t=$(($(date +%s) - t)); c=$((c - $(charge))); f=$(cat $B/charge_full 2>/dev/null || echo 0)
	[ "$(cat $B/status 2>/dev/null)" = Discharging ] && [ $t -ge 600 ] && [ $c -ge 0 ] && [ $f -gt 0 ] || return
	echo "$t $((c * 1000 / f)) $how" > $D/last; say "$t seconds took $c uAh of $f"
}
awake() {
	echo $L > /sys/power/wake_lock; awake=1; rm -f $D/asleep
	n=$(stat success); f=$(stat fail)
	say "back from $how sleep, slept $((n - slept)) times, $((f - failed)) attempts failed $([ $f != $failed ] && echo "($(stat last_failed_dev) $(stat last_failed_step))")"
	[ $n != $slept ] && rm -f $D/lost
	slept=$n; failed=$f
}
# One deep sleep that a clock ends. The Mac shows its screen again by itself, or it needs its power button and gets "failed" above.
# One small core stays up a second longer and writes down how far the others got; the next start prints that note
try() {
	echo refused > $D/deep; enclave; can || { say "deep sleep is not possible here"; return; }
	key SLEEP; i=0; while screen && [ $i -lt 20 ]; do sleep 0.5; i=$((i + 1)); done
	screen && { say "the screen stayed on"; return; }
	r=/sys/class/rtc/rtc0/wakealarm; echo 0 > $r; echo +40 > $r || { say "no clock to wake it"; key WAKEUP; return; }
	o=/sys/module/apple_sleep/parameters/observer_ms; echo 900 > $o; level deep deep; echo deep > $D/asleep; sync; idle
	i=0; while [ $(stat success) = $slept ] && [ $i -lt 3 ]; do echo mem > /sys/power/state; i=$((i + 1)); done 2>/dev/null
	echo 0 > /sys/module/apple_sleep/parameters/observer_ms; echo 0 > $r
	if [ $(stat success) != $slept ]; then echo yes > $D/deep; say "deep sleep: it came back"
	else say "deep sleep was refused ($(stat last_failed_dev) $(stat last_failed_step)): $(dmesg | grep -i "apple.sleep.*refus" | tail -1 | cut -c1-150)"; fi
	awake; sync; level s2idle light; key WAKEUP
	i=0; while ! screen && [ $i -lt 20 ]; do sleep 0.5; i=$((i + 1)); done
}
level s2idle light; say "light sleep, deep: $(deep)"; [ "$(deep)" = yes ] && enclave &
awake=1; slept=$(stat success); failed=$(stat fail)
while sleep 2; do
	if screen; then
		if [ $awake = 0 ]; then awake; end; fi
		[ "$(deep)" = try ] && try
	elif [ $awake = 1 ]; then
		if [ "$(deep)" = yes ] && [ -z "$refused" ] && can; then level deep deep; else level s2idle light; fi
		begin; echo $how > $D/asleep; sync; awake=0
		[ $how = deep ] && idle
		echo $L > /sys/power/wake_unlock
	elif [ $how = deep ] && [ $(stat success) = $slept ] && [ $(($(stat fail) - failed)) -ge 3 ]; then
		# The kernel says no before anything is off. Light sleep then, until the next start
		say "deep sleep was refused ($(stat last_failed_dev) $(stat last_failed_step))"
		refused=1; level s2idle light; echo light > $D/asleep; sync
	fi
done
