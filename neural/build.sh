#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# own-neural for Android. QEMU=1 lets the processor do the work, for the virtual machine
set -e; cd "$(dirname "$0")"; W=$(cd ../work && pwd -P); L=/opt/homebrew/opt/llvm/bin; S=$W/gpu/sr; A=$W/codec/src
mkdir -p $W/own
$L/clang++ --target=aarch64-linux-android35 --sysroot=$S -stdlib++-isystem $S/cxx -std=c++20 -O2 -fPIC -fno-rtti -fno-exceptions -fstack-protector-strong -fvisibility=hidden -D__ANDROID_VENDOR__ -D__ANDROID_VNDK__ -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE \
	-Wall -mno-outline-atomics -ffile-prefix-map=$PWD=neural ${QEMU:+-DPRETEND} -I. -I$A/ndk/include_ndk -I$A/ndk/include_platform -isystem $W/gpu/mesa/include/android_stub -idirafter $W/hdr/usr/include \
	-fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -pie -Wl,-dynamic-linker,/system/bin/linker64 -Wl,--gc-sections -Wl,-z,max-page-size=16384 -Wl,--allow-shlib-undefined \
	$W/gpu/start.o service.cpp network.cpp trial.cpp program.cpp engine.cpp $W/../x/system/system/lib64/libbinder_ndk.so -lc++ -lm -ldl -lc $(ls /opt/homebrew/opt/llvm/lib/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a 2>/dev/null) -o $W/own/neural
$L/llvm-strip $W/own/neural
