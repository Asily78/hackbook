#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# All tests of the installation, side by side. sh run.sh WORK PARTS   (a folder that does not exist, and the output of setup/pack.py)
cd "$(dirname "$0")"; w=$1; mkdir -p "$w"
sh build.sh install "$w/install" && sh ../../setup/finish/build.sh "$w/hackbook.app" && sh ../../setup/finish/build.sh "$w/finish.app" -DTEST || exit 1
for t in partitions beside gap refusals all; do rm -rf "$w/$t"; "$w/install" "$w/$t" "$2" "$w/hackbook.app" "$w/finish.app/Contents/MacOS/hackbook" $t > "$w/$t.txt" 2>&1 & done; wait
for t in partitions beside gap refusals all; do tail -2 "$w/$t.txt"; done; ! grep -q FAIL "$w"/*.txt
