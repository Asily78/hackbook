# SPDX-License-Identifier: GPL-3.0-or-later
"""Turns the folder of clip.swift into system/clip.bin: what the H.264 headers say as numbers, the slice, and the sum of the right picture. python3 pack.py FOLDER"""
import struct, sys
from pathlib import Path
d = Path(sys.argv[1])
class Bits:
    def __init__(s, b): s.b = b.replace(b"\0\0\3", b"\0\0"); s.p = 8
    def u(s, n=1):
        v = 0
        for _ in range(n): v = v << 1 | s.b[s.p >> 3] >> 7 - (s.p & 7) & 1; s.p += 1
        return v
    def ue(s):
        z = 0
        while not s.u(): z += 1
        return (1 << z) - 1 + s.u(z)
    def se(s): v = s.ue(); return (v + 1) // 2 if v & 1 else -(v // 2)
    def more(s): t = len(s.b) * 8; return s.p < t - 1 - next(i for i in range(8) if s.b[-1] >> i & 1)
b = Bits((d / "sps").read_bytes())
profile, limits, level, sid = b.u(8), b.u(8), b.u(8), b.ue()
assert profile == 100 and b.ue() == 1 and b.ue() == 0 and b.ue() == 0 and not b.u() and not b.u()	# 4:2:0, 8 bits, no matrices
frame_bits, order = b.ue(), b.ue()
order_bits = b.ue() if order == 0 else 0
assert order in (0, 2)
refs, gaps, wide, high, whole = b.ue(), b.u(), b.ue(), b.ue(), b.u()
assert whole
sps_flags = 0x10 | (0x40 if b.u() else 0) | (8 if gaps else 0)
b = Bits((d / "pps").read_bytes())
pid, _, cabac, bottom, groups, l0, l1, weighted, bipred, qp, qs, cqp, deblock, constrained, redundant = b.ue(), b.ue(), b.u(), b.u(), b.ue(), b.ue(), b.ue(), b.u(), b.u(2), b.se(), b.se(), b.se(), b.u(), b.u(), b.u()
assert not groups and not redundant and not bottom
big, cqp2 = 0, cqp
if b.more():
    big = b.u(); assert not b.u(); cqp2 = b.se()
pps_flags = cabac | weighted << 2 | deblock << 3 | constrained << 4 | big << 6
f, at, slices = (d / "frame").read_bytes(), 0, []
while at < len(f):
    n = int.from_bytes(f[at:at + 4], "big"); nal = f[at + 4:at + 4 + n]; at += 4 + n
    if nal[0] & 31 == 5: slices.append(nal)
b = Bits(slices[0][:64])
assert b.ue() == 0 and b.ue() in (2, 7) and b.ue() == pid
number, idr, start, lsb, order_size = b.u(frame_bits + 4), b.ue(), b.p, 0, 0
if order == 0: lsb = b.u(order_bits + 4); order_size = order_bits + 4
assert number == 0
data = b"".join(b"\0\0\1" + s for s in slices); right = (d / "nv12").read_bytes()
h = 0xcbf29ce484222325
for (v,) in struct.iter_unpack("<Q", right): h = (h ^ v) * 0x100000001b3 & 0xffffffffffffffff
head = struct.pack("<24i", profile, limits, level, sid, frame_bits, order, order_bits, refs, wide, high, sps_flags, pid, l0, l1, bipred, qp, qs, cqp, cqp2, pps_flags, slices[0][0] >> 5 & 3, idr, lsb, order_size)
out = b"OWNCLIP1" + struct.pack("<4IQ", 1920, 1080, len(data), 0, h) + head + data
(Path(__file__).resolve().parents[2] / "system/clip.bin").write_bytes(out); print(len(slices), "slices", len(out), "bytes", (wide + 1) * 16, (high + 1) * 16, "flags", sps_flags, pps_flags, "order", order)
