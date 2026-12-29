#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# own-apps, the test that uses the Neural Engine as an app does
set -e; cd "$(dirname "$0")"; W=$(cd ../../work && pwd -P); L=/opt/homebrew/opt/llvm/bin; S=$W/gpu/sr
$L/clang++ --target=aarch64-linux-android35 --sysroot=$S -stdlib++-isystem $S/cxx -std=c++20 -O2 -fPIC -fno-rtti -fno-exceptions -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE -Wall -mno-outline-atomics \
	-fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -pie -Wl,-dynamic-linker,/system/bin/linker64 -Wl,-z,max-page-size=16384 \
	$W/gpu/start.o apps.cpp -lc++ -lm -ldl -lc $(ls /opt/homebrew/opt/llvm/lib/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a 2>/dev/null) -o $W/own/apps
