#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Test only: the player and the videos for the virtual machine, called by system/build.sh
set -e; cd "$(dirname "$0")"; W=$(cd ../../work && pwd -P); L=/opt/homebrew/opt/llvm/bin; S=$W/codec/src/cros-codecs-0.0.6/src/codec; O=$W/own/play; mkdir -p $O
$L/clang --target=aarch64-linux-android35 --sysroot=$W/gpu/sr -O1 -mno-outline-atomics -fPIC -pie -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -Wl,-dynamic-linker,/system/bin/linker64 -Wl,--allow-shlib-undefined -Wl,-z,max-page-size=16384 \
	$W/gpu/start.o play.c $W/../x/system/system/lib64/libmediandk.so $W/../x/system/system/lib64/libbinder_ndk.so $W/../x/system/system/lib64/libnativewindow.so -lc -o $O/play
for f in h264/test_data/test-25fps.h264 h264/test_data/64x64-I-P-B-P.h264 h264/test_data/test-25fps-interlaced.h264 vp9/test_data/test-25fps.vp9 vp9/test_data/resolution_change_500frames-vp9.ivf vp9/test_data/vp90-2-10-show-existing-frame.vp9.ivf av1/test_data/test-25fps.av1.ivf; do python3 -I pieces.py $S/$f $O/$(basename $f | tr . -).bin; done
