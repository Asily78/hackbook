#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# Everything of ours that Setup needs: the small programs, the first files and the layer over Google's files. system/build.sh
# QEMU=1 makes the parts for the virtual machine: radios and a trackpad that are not there.
set -e
cd "$(dirname "$0")"; here=$PWD; work=${here:h}/work; llvm=/opt/homebrew/opt/llvm/bin
include=$($llvm/clang -print-resource-dir)/include
mkdir -p $work/own $work/rd/mods $work/parts
for f in init lines bt mac camera chips ../tests/padplay; do
	$llvm/clang --target=aarch64-linux-gnu -Os -Wall -Wno-unused-result -static -nostdlib -ffreestanding -fno-stack-protector \
		-fno-unwind-tables -fno-asynchronous-unwind-tables -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld \
		-nostdinc -isystem $include -include $work/linux/tools/include/nolibc/nolibc.h -I$work/hdr/usr/include \
		-I$work/linux/tools/include/nolibc -Wl,-z,max-page-size=65536 -s ${QEMU:+-DFAKE} -o $work/own/${f:t} $f.c
done
if [[ -n $QEMU ]]; then OWN_DECODER=visl sh ../video/build.sh; sh ../tests/video/build.sh; else sh ../video/build.sh; if grep -aq visl $work/own/video; then print -u2 "own-video is the one for the tests"; exit 1; fi; fi
sh ../neural/build.sh; if [[ -n $QEMU ]]; then sh ../tests/neural/build.sh; elif grep -aq "pretend engine" $work/own/neural; then print -u2 "own-neural is the one for the tests"; exit 1; fi
sh ../finger/build.sh; if [[ -z $QEMU ]] && grep -aq "test reader" $work/own/finger; then print -u2 "own-finger is the one for the tests"; exit 1; fi
$llvm/clang --target=aarch64-linux-android35 --sysroot=$work/gpu/sr -Wall -Os -fPIC -shared -fvisibility=hidden -fno-stack-protector -fuse-ld=lld \
	--ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -Wl,-z,max-page-size=65536 -Wl,-soname,libown-mic.so -s -o $work/own/mic.so mic.c -lc
rm -rf $work/rd/mods; python3 order.py $work/out $work/rd/mods
print -l cfg80211 own_keylight snd_aloop uvcvideo own_camera vhci_hcd ${QEMU:+padtest} > $work/rd/mods/always
python3 first.py; python3 layer.py
cp $work/out/arch/arm64/boot/Image cmdline $work/parts/
for b in $(sed -n 's/^ *Kind("\([0-9A-Z]*\)".*/\1/p' ../setup/Kinds.swift); do
	f=($work/out/arch/arm64/boot/dts/apple/t*-${b:l}-fw27.dtb(N) $work/out/arch/arm64/boot/dts/apple/t*-${b:l}.dtb(N)); cp $f[1] $work/parts/${b:l}.dtb	# M2 has one of its own for what macOS 27 installs
done
