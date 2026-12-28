# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes neural.bin for system/chips.c: our two test networks, compiled and answered by the macOS of this Mac. The result is for
this Mac only and never part of a release. python3 make.py WORKFOLDER NEURAL.BIN"""
import struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import program
here, work, to = Path(__file__).resolve().parent, Path(sys.argv[1]).resolve(), Path(sys.argv[2])
work.mkdir(parents=True, exist_ok=True)
subprocess.run(["/usr/bin/clang", "-fobjc-arc", "-O2", "-Wall", "-arch", "arm64", "-framework", "Foundation", "-framework", "IOSurface", str(here / "neural.m"), "-o", str(work / "neural")], check=True)
subprocess.run([sys.executable, str(here / "models.py"), str(work)], check=True)
pad = lambda b: b + bytes(-len(b) % 8)
def total(b):
    h = 0xcbf29ce484222325
    for (v,) in struct.iter_unpack("<Q", b): h = (h ^ v) * 0x100000001b3 & 0xffffffffffffffff
    return h
out = b""
for name, millions in ("exact", 0), ("speed", 68719):
    d = work / name
    subprocess.run([work / "neural", "compile", d], check=True)
    b, size = (d / "model.hwx").read_bytes(), (d / "input.bin").stat().st_size
    us = subprocess.run([work / "neural", "run", d, str(size)], check=True, stdout=subprocess.PIPE, text=True).stdout.strip()
    tables, right = list(program.make(b).values()), (d / "expected.bin").read_bytes()
    out += struct.pack("<8IQ", len(b), *map(len, tables), size, len(right), millions, total(right)) + pad(b) + b"".join(map(pad, tables))
    print(name, "takes macOS", us, "microseconds;", len(right), "bytes come out")
to.write_bytes(b"OWNNEUR1" + struct.pack("<2I", 2, 0) + out)
