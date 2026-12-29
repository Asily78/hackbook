#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Somebody restarts the Mac or turns it off. Then whatever was still being tried has not stopped it, however short this start was.
# Without a desktop it does not count: Android also restarts by itself when it cannot go on.
[ "$(getprop sys.boot_completed)" = 1 ] || exit
rm -f /metadata/own-sleep/asleep /metadata/own-gpu/tries /metadata/own-gpu/tests /metadata/own-chips/*.tries; sync
echo "<4>hackbook: a normal end" > /dev/kmsg
