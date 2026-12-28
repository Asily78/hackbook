# SPDX-License-Identifier: GPL-3.0-or-later
# Test only: a shell for the test on the second port of the virtual machine
echo "<4>hackbook: test: shell" > /dev/kmsg
stty raw -echo < /dev/hvc0
while :; do /system/bin/sh < /dev/hvc0 > /dev/hvc0 2>&1; sleep 1; done
