#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# own-video for Android. OWN_DECODER=visl takes the test driver of Linux instead, for the virtual machine
set -e; cd "$(dirname "$0")"; W=$(cd ../work && pwd -P); L=/opt/homebrew/opt/llvm/bin; S=$W/gpu/sr; A=$W/codec/src; O=$W/video; V=$W/google/vendor/lib64
[ -f core/src/kernel.rs ] || sh bindings.sh $W
(cd core && RUSTC_BOOTSTRAP=1 CARGO_TARGET_DIR=$O/rust RUSTFLAGS="--remap-path-prefix=$PWD=video --remap-path-prefix=$HOME=home" cargo rustc --release --offline -Zbuild-std=std,panic_unwind --target aarch64-linux-android --crate-type staticlib)
F="--target=aarch64-linux-android35 --sysroot=$S -stdlib++-isystem $S/cxx -std=c++20 -O2 -fPIC -fno-rtti -fno-exceptions -fstack-protector-strong -fvisibility=hidden -D__ANDROID_VENDOR__ -D__ANDROID_VNDK__ -Wall -Wno-deprecated-enum-enum-conversion -Wno-reorder -Wno-deprecated-anon-enum-enum-conversion -mno-outline-atomics -Wno-invalid-specialization -D_LIBCPP_PROVIDES_DEFAULT_RUNE_TABLE -include include/bionic.h -Wno-unused -Wno-deprecated-declarations -ffile-prefix-map=$PWD=video -ffile-prefix-map=$A=android
	-I. -Iinclude -I$A/c2/core/include -I$A/c2/vndk/include -I$A/c2/components/base/include -I$A/ndk/include_cpp -I$A/ndk/include_ndk -I$A/ndk/include_platform -isystem $W/gpu/mesa/include/android_stub"
mkdir -p $O/o $W/own; P=
for f in main.cpp component.cpp interface.cpp $A/c2/components/base/SimpleC2Interface.cpp; do $L/clang++ $F -c $f -o $O/o/$(basename $f .cpp).o 2> $O/o/$(basename $f .cpp).log & P="$P $!"; done
B=; for p in $P; do wait $p || B=1; done; cat $O/o/*.log; [ -z "$B" ]
$L/clang++ --target=aarch64-linux-android35 --sysroot=$S -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -pie -Wl,-dynamic-linker,/system/bin/linker64 -Wl,--gc-sections -Wl,-z,max-page-size=16384 -Wl,--allow-shlib-undefined \
	$W/gpu/start.o $O/o/*.o $O/rust/aarch64-linux-android/release/libown_video_core.a -L$V $V/libcodec2_aidl.so $V/libcodec2_vndk.so $V/libcodec2.so $W/../x/system/system/lib64/libbinder_ndk.so -llog -lc++ -lm -ldl -lc $(ls /opt/homebrew/opt/llvm/lib/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a 2>/dev/null) -o $O/own-video
$L/llvm-strip $O/own-video; cp $O/own-video $W/own/video
