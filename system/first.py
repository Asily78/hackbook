# SPDX-License-Identifier: GPL-3.0-or-later
"""The kernel's first files. Setup adds the program of the trackpad behind them."""
import subprocess
from pathlib import Path
R = Path(__file__).resolve().parents[1] / "work"
def cpio(items):
    out, ino = bytearray(), 1
    for name, mode, data, rdev in [*items, ("TRAILER!!!", 0, b"", (0, 0))]:
        n = name.encode() + b"\0"
        out += b"070701" + b"".join(b"%08X" % v for v in (ino, mode, 0, 0, 1, 0, len(data), 0, 0, *rdev, len(n), 0)) + n
        out += bytes(-len(out) % 4) + data; out += bytes(-len(out) % 4); ino += 1
    return bytes(out)
none = (0, 0)
items = [("dev", 0o40755, b"", none), ("dev/console", 0o20600, b"", (5, 1)), ("changes", 0o40755, b"", none), ("mods", 0o40755, b"", none), ("init", 0o100755, (R / "own/init").read_bytes(), none)]
items += [("mods/" + p.name, 0o100644, p.read_bytes(), none) for p in sorted((R / "rd/mods").iterdir())]
kernel = R / "out/arch/arm64/boot/Image"	# An update names the kernels it goes with, by this name
import hashlib
k = hashlib.sha256(kernel.read_bytes())
for p in sorted((R / "rd/mods").iterdir()): k.update(p.name.encode() + p.read_bytes())
(R / "own/kernel").write_text(k.hexdigest()[:16] + "\n"); items.append(("kernel", 0o100644, (R / "own/kernel").read_bytes(), none))
for f in ("lib", "lib/firmware", "lib/firmware/apple"): items.append((f, 0o40755, b"", none))
to = R / "parts"; to.mkdir(exist_ok=True)
b = subprocess.run(["/opt/homebrew/bin/zstd", "-q", "-19", "-c"], input=cpio(items), stdout=subprocess.PIPE, check=True).stdout
(to / "first.img").write_bytes(b + bytes(-len(b) % 4)); print("first files", len(b) >> 20, "MB")
