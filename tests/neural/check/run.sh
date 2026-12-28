#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Asks the driver's own checks about neural.bin, in a virtual machine of a few seconds. sh run.sh NEURAL.BIN   (kernel/build.sh first)
set -e
n=$(cd "$(dirname "$1")" && pwd)/$(basename "$1"); cd "$(dirname "$0")"; h=$PWD; R=$h/../../..; W=$(cd "$R/work" && pwd -P); L=/opt/homebrew/opt/llvm/bin/clang; t=$W/t/anecheck; mkdir -p "$t"
rm -f anecheck.o	# make does not see a new neural.bin
bash "$R/kernel/make.sh" M="$h" KCFLAGS="-DNEURAL='\"$n\"'" modules > "$t/build.log" 2>&1 || { tail -20 "$t/build.log"; exit 1; }
$L --target=aarch64-linux-gnu -Os -static -nostdlib -ffreestanding -fno-stack-protector -fuse-ld=lld --ld-path=/opt/homebrew/opt/lld/bin/ld.lld -nostdinc -isystem "$($L -print-resource-dir)/include" \
	-include "$W/linux/tools/include/nolibc/nolibc.h" -I"$W/hdr/usr/include" -I"$W/linux/tools/include/nolibc" -Wl,-z,max-page-size=65536 -s -o "$t/init" init.c
python3 - "$t" "$h/anecheck.ko" "$W/out/drivers/accel/ane" <<'P'
import sys
from pathlib import Path
t, m, d = map(Path, sys.argv[1:])
o = bytearray()
f = [("dev", 0o40755, b"", (0, 0)), ("dev/console", 0o20600, b"", (5, 1)), ("init", 0o100755, (t / "init").read_bytes(), (0, 0)), ("anecheck.ko", 0o100644, m.read_bytes(), (0, 0))]
f += [(p.name, 0o100644, p.read_bytes(), (0, 0)) for p in sorted(d.glob("ane_*.ko"))]
for i, (n, mode, b, dev) in enumerate([*f, ("TRAILER!!!", 0, b"", (0, 0))], 1):
    n = n.encode() + b"\0"
    o += b"070701" + b"".join(b"%08X" % v for v in (i, mode, 0, 0, 1, 0, len(b), 0, 0, *dev, len(n), 0)) + n
    o += bytes(-len(o) % 4) + b; o += bytes(-len(o) % 4)
(t / "first.img").write_bytes(o)
P
qemu-system-aarch64 -M virt,highmem=on -accel hvf -cpu host -m 1024 -nographic -nodefaults -serial stdio -kernel "$W/out/arch/arm64/boot/Image" -initrd "$t/first.img" -append "console=ttyAMA0 panic=-1" -no-reboot < /dev/null > "$t/log" 2>&1 &
p=$!; i=0; while kill -0 $p 2>/dev/null && [ $i -lt 40 ]; do sleep 1; i=$((i + 1)); done; kill $p 2>/dev/null || true
grep -aE "anecheck|did not load" "$t/log" || tail -5 "$t/log"; grep -q "anecheck: PASS" "$t/log"
