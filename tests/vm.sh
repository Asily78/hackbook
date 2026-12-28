#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the parts of work/parts on a disk image, the way Setup does, for tests/mac. sh vm.sh GOOGLE.zip   (QEMU=1 system/build.sh first)
set -e
cd "$(dirname "$0")/.."; W=$PWD/work/t/run; mkdir -p "$W/i"; rm -rf "$W/Parts" "$W/vm" "$W/w"
[ -d "$W/Tools" ] || sh setup/tools.sh "$W/Tools"; python3 setup/pack.py "$W/Parts" --test
sh tests/setup/build.sh make "$W/system" & sh tests/setup/build.sh install "$W/i/install" & sh setup/finish/build.sh "$W/i/hackbook.app" & sh setup/finish/build.sh "$W/i/finish.app" -DTEST & wait
mkdir -p "$W/w"; cp work/t/neural.bin "$W/w/" 2>/dev/null || true	# From tests/neural, when it was made
"$W/system" "$W/Parts" "$W/Tools" "$W/w" "$1" | tail -1
"$W/i/install" "$W/vm" "$W/Parts" "$W/i/hackbook.app" "$W/i/finish.app/Contents/MacOS/hackbook" vm "$W/w/system" 2>&1 | tail -1
