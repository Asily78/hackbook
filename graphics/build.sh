#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# The Vulkan driver for Android. graphics/build.sh [new]   Without "new" only what changed
set -e; R=${0:A:h:h}; W=$R/work; G=$(cd $W/gpu && pwd -P); L=/opt/homebrew/opt/llvm/bin
export PATH=$G/venv/bin:/opt/homebrew/opt/bison/bin:/opt/homebrew/opt/flex/bin:$PATH
if [ "$1" = new ]; then
	for n in android host; do sed "s#@WORK@#${G:h}#g" $R/graphics/$n.ini > $G/$n.ini; done; rm -rf $G/b
	python3 $R/graphics/sysroot.py $G/sr
	for f in crt.c start.S; do $L/clang --target=aarch64-linux-android35 --sysroot=$G/sr -O2 -fPIC -c $R/graphics/$f -o $G/${f:r}.o; done
	meson setup $G/b $G/mesa --cross-file $G/android.ini --native-file $G/host.ini --buildtype release -Db_ndebug=true --wrap-mode nofallback -Dplatforms=android -Dplatform-sdk-version=36 -Dandroid-stub=true -Dandroid-libbacktrace=disabled -Dandroid-strict=false -Dvulkan-drivers=aurora -Dgallium-drivers= -Degl=disabled -Dgbm=disabled -Dglx=disabled -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled -Dexpat=disabled -Dxmlconfig=disabled -Dzstd=disabled -Dmesa-clc=system -Dprecomp-compiler=system -Dbuild-tests=false -Dvideo-codecs= -Dlibunwind=disabled -Dvalgrind=disabled -Dshader-cache=enabled
fi
ninja -C $G/b -j 8 src/aurora/vulkan/libvulkan_aurora.so
mkdir -p $W/own/gpu; $L/llvm-strip -o $W/own/gpu/vulkan.aurora.so $G/b/src/aurora/vulkan/libvulkan_aurora.so
$L/clang --target=aarch64-linux-android35 --sysroot=$G/sr -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -I$G/mesa/include -I$G/mesa/include/android_stub -O2 -fPIE -pie -Wl,-dynamic-linker,/system/bin/linker64 $G/start.o $R/graphics/test.c -o $W/own/gpu/test -lnativewindow -ldl -lc
