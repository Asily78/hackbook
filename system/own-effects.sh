#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Google's effects for video calls (blur, light, framing) work inside the camera service: when they fail, no app gets a picture.
# They are on when the GPU draws. When the service ends because of them twice, or cannot start them, the camera goes on without
# them, until another version of ours is installed. Runs again whenever the camera service starts.
S=vendor.camera.provider-usb; F=/vendor/etc/camera/effect_config_usb.json; D=/metadata/own-effects
say() { echo "<4>hackbook: effects: $*" > /dev/kmsg; }
on() { grep -q VcEffects $F; }
plain() {	# $1: why
	say "left out, $1"
	on && { umount $F; setprop ctl.restart $S; }
	exit
}
[ "$(getprop ro.hardware.vulkan)" = aurora ] || plain "the GPU does not draw"
mkdir -p $D; chmod 700 $D
id=$(cat /vendor/etc/own/gpu-id /vendor/etc/own/effects.json /proc/version | md5sum | cut -c1-12)
[ "$(cat $D/id 2>/dev/null)" = "$id" ] || { rm -f $D/off; echo $id > $D/id; }
[ -e $D/off ] && plain "they failed before: $(cat $D/off)"
off() { echo "$1" > $D/off; sync; plain "$1"; }
if ! on; then	# The service has read its list already
	mount -o bind /vendor/etc/own/effects.json $F && setprop ctl.restart $S || say "no way to switch them on"
	exit
fi
[ $(logcat -d -b crash -v raw | grep -c "^pid: .*camera.provider-usb") -ge 2 ] && off "the camera service stopped twice"
say on
# Asks only for the lines of this one service, so nothing wakes up while the camera rests
for i in 1 2 3 4 5; do p=$(pidof android.hardware.camera.provider-usb-service.android-desktop) && break; sleep 1; done
logcat --pid=${p:-0} -v raw | while read -r l; do
	case $l in *"error from VC stream manipulator error"*) echo "${l##*manipulator error: }" | cut -c1-200; break;; esac
done | { read -r why && off "$why"; }
