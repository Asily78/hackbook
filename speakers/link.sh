#!/bin/sh
# Android links with its own C library; what unwinds a stack is not there and not needed
W=$(cd "$(dirname "$0")/../work" && pwd -P); G=$W/gpu; L=/opt/homebrew/opt/llvm/bin; T=$W/t
if [ ! -f $T/unw/libunwind.a ]; then mkdir -p $T/unw; cat > $T/unw/u.c <<'C'
#define F(n) void *n(void) { return 0; }
F(_Unwind_Backtrace) F(_Unwind_GetIP) F(_Unwind_GetIPInfo) F(_Unwind_GetCFA) F(_Unwind_FindEnclosingFunction) F(_Unwind_GetTextRelBase) F(_Unwind_GetDataRelBase) F(_Unwind_GetLanguageSpecificData) F(_Unwind_GetRegionStart) F(_Unwind_SetGR) F(_Unwind_SetIP) F(_Unwind_Resume) F(_Unwind_RaiseException) F(_Unwind_DeleteException)
C
$L/clang --target=aarch64-linux-android35 -c $T/unw/u.c -o $T/unw/u.o; $L/llvm-ar rcs $T/unw/libunwind.a $T/unw/u.o; fi
a=; for x in "$@"; do case "$x" in -lgcc|-lgcc_s) ;; *) a="$a '$x'";; esac; done
eval exec $L/clang --target=aarch64-linux-android35 --sysroot=$G/sr -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostartfiles -nodefaultlibs -Wl,-dynamic-linker,/system/bin/linker64 $G/start.o -L$T/unw $a -lm -ldl -lc $(ls /opt/homebrew/opt/llvm/lib/clang/*/lib/linux/libclang_rt.builtins-aarch64-android.a 2>/dev/null)
