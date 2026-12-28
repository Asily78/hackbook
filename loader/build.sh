#!/bin/zsh
# The second start stage: Aura with our patch and our name. loader/build.sh
set -e
cd "$(dirname "$0")"; here=$PWD; work=$here/../work; mkdir -p $work/logo $work/parts
/usr/bin/python3 logo.py small $work/logo
export RUSTC_WRAPPER=$here/rustc.sh RUSTC_BOOTSTRAP=1 CARGO_UNSTABLE_BUILD_STD=core,alloc,compiler_builtins CARGO_UNSTABLE_BUILD_STD_FEATURES=compiler-builtins-mem
export PATH=/opt/homebrew/opt/llvm/bin:/opt/homebrew/opt/lld/bin:/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin
gmake -C $work/aura -j10 CHAINLOADING=1 ESP_STAGE2=1 BUILTIN_LOGO=hackbook LOGO_DIR=${work:A}/logo ARCH=aarch64-linux-gnu-
cp $work/aura/build/aura.bin $work/parts/stage2.bin
/usr/bin/python3 logo.py wide start.z $work/parts/start.z
