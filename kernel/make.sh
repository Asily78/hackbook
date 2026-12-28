#!/bin/bash
# The kernel on macOS. kernel/make.sh Image modules -j8
R=$(cd "$(dirname "$0")/.." && pwd); W=$(cd "$R/work" && pwd -P); B=/opt/homebrew
export PATH=$B/opt/gnu-sed/libexec/gnubin:$B/opt/findutils/libexec/gnubin:$B/opt/coreutils/libexec/gnubin:$B/opt/gawk/libexec/gnubin:$B/opt/llvm/bin:$B/opt/lld/bin:$B/opt/bindgen/bin:$B/bin:/usr/bin:/bin:/usr/sbin:/sbin
export LIBCLANG_PATH=$B/opt/llvm/lib KBUILD_BUILD_HOST=hackbook KBUILD_BUILD_USER=hackbook
exec gmake -C "$W/linux" O="$W/${OUT:-out}" ARCH=arm64 LLVM=1 LOCALVERSION= RUST_LIB_SRC=$B/lib/rustlib/src/rust/library HOSTCFLAGS="-I$R/kernel/host -D_UUID_T -D__GETHOSTUUID_H" HOSTLDFLAGS="-L$B/opt/openssl@3/lib" "$@"
