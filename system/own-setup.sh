#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs when Android has started.
say() { echo "<4>hackbook: $*" > /dev/kmsg; }
trap wait EXIT
say "Android has started after $(cut -d' ' -f1 /proc/uptime) seconds"
svc power stayon false	# Sleep: the power button, the closed lid, or nobody there. own-sleep.sh watches that it wakes up again
[ -e /data/vendor/own-lid ] || { settings put global lid_behavior 1; : > /data/vendor/own-lid; }	# Once, then it is up to Settings
say "user $(am get-current-user), display $(wm size), density $(wm density)"
# init.c now loads the drivers that have not been tried on this Mac yet, one after the other
# The light under the keys belongs to Android from here on: Option with F1 or F2, Settings, and off when nobody types
echo own-keylight > /sys/class/leds/kbd_backlight/trigger
chown system:system /sys/class/leds/*:white:kbd_backlight/brightness
if [ ! -e /data/vendor/own-light ]; then	# The first time: on, half way. Android only takes the key from the keyboard the light belongs to
	for l in /sys/class/leds/*:white:kbd_backlight/device/input/input*/event*; do
		for i in 1 2 3 4 5; do for v in 1 0; do sendevent /dev/input/${l##*/} 1 230 $v; sendevent /dev/input/${l##*/} 0 0 0; done; sleep 0.3; done
		: > /data/vendor/own-light
	done
fi
(sleep 45; sh /vendor/bin/own-gpu.sh test; sleep 90; sh /vendor/bin/own-gpu.sh ok) &	# The new drivers come first, five seconds each
sleep 5
echo "add 00000000-0000-4000-8000-000000000001 HACKBOOK=1" > /sys/class/mem/null/uevent

# A start with a display driver that nobody has seen yet. Who gets through Google's setup sees the picture. Without that, My Mac asks
new=; [ "$(settings get global device_provisioned)" = 1 ] || new=1
case "$(getprop vendor.own.display) $(getprop vendor.own.monitors)" in *ask*) (
	while u=$(am get-current-user); [ "$u" = 0 ] || [ "$(am get-started-user-state $u)" != RUNNING_UNLOCKED ]; do sleep 3; done
	if [ "$new" ] && [ "$(getprop vendor.own.monitors)" != ask ]; then
		until [ "$(settings --user $u get secure user_setup_complete)" = 1 ] || [ -e /dev/own-skipped ]; do sleep 3; done
		[ -e /dev/own-skipped ] || { echo "add 00000000-0000-4000-8000-000000000002 HACKBOOK=2" > /sys/class/mem/null/uevent; setprop vendor.own.display on; say "display: somebody sees it"; exit; }
	fi
	sleep 8; am start --user $u -n io.github.asily78.mymac/.Main --ei page 1 ) > /dev/null 2>&1 & ;; esac

# Android plays to own-speaker, which finds the headphones and the speakers. The jack: as loud as the source, less a safe step; how
# loud it plays is Android's own volume
start own-speaker
(for i in $(seq 1 45); do [ -e /dev/snd/controlC1 ] && break; sleep 2; done
say "sound: $(tr '\n' ' ' < /proc/asound/cards | tr -s ' ')"
[ -e /dev/snd/controlC1 ] && tinymix -D 1 "Jack DAC Playback Volume" 236 236 2>&1 | while read l; do say "sound: $l"; done
) &
[ -e /dev/snd/controlC2 ] || { say "sound: no loop"; setprop ro.boot.audio.tinyalsa.ignore_output true; setprop ctl.restart vendor.audio-hal-aidl; }
pm grant --user "$(am get-current-user)" io.github.asily78.mymac android.permission.POST_NOTIFICATIONS 2>/dev/null	# Only says that an update is there
(sleep 60; start own-sleep) &
(sleep 100; sh /vendor/bin/own-chips.sh) &
# How far the Secure Enclave got, for the report
(sleep 120; for d in /sys/bus/platform/devices/*.sep/diag/*; do case $d in *digest|*identity) continue;; esac; [ -f "$d" ] && say "enclave: ${d##*/} $(head -c 200 $d 2>/dev/null | tr '\n' ' ')"; done) &
# What is in the USB-C ports, for the report: the first ten minutes, only when it changes
(old=; for i in $(seq 1 60); do
	new=$(cd /sys/class/typec 2>/dev/null && for p in port?; do echo "$p $(cat $p/data_role) $(ls -d $p-partner 2>/dev/null)"; done | tr '\n' ' '; cd /sys/bus/usb/devices 2>/dev/null && for d in *; do [ -f $d/product ] && echo "$d $(cat $d/speed)"; done | tr '\n' ' ')
	[ "$new" = "$old" ] || say "usb: $new"
	old=$new; sleep 10
done) &
[ -f /vendor/etc/own/test.sh ] && sh /vendor/etc/own/test.sh &

# Google's setup asks for a network and has no way past it. When this start has none at all, end it and show the desktop;
# an account can be added in Settings once there is a network.
user=$(am get-current-user)
[ "$user" = 0 ] && [ "$(settings get global device_provisioned)" = 1 ] && exit	# Set up earlier, and nobody has signed in yet
[ "$(settings --user $user get secure user_setup_complete)" = 1 ] && exit
for i in $(seq 1 18); do
	sleep 5
	ls /sys/class/net | grep -qE "^(wlan|eth|usb|rndis|en)" && { say "network: $(ls /sys/class/net | tr '\n' ' ')"; exit; }
done
say "no network, going on without Google's setup"
: > /dev/own-skipped
settings put global device_provisioned 1
for u in 0 $user; do
	settings --user $u put secure user_setup_complete 1
	for p in com.google.android.setupwizard com.google.android.desktop.setupwizard; do pm disable-user --user $u $p; done
done > /dev/null 2>&1
am start --user $user -a android.intent.action.MAIN -c android.intent.category.HOME 2>&1 | while read l; do say "$l"; done
