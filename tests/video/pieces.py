# SPDX-License-Identifier: GPL-3.0-or-later
"""Test only: cuts a video into the pieces a player hands over. pieces.py IN OUT   (each piece: its length in 4 bytes, then the data)"""
import re, struct, sys
d = open(sys.argv[1], "rb").read()
if d[:4] == b"DKIF":
    out, i = [], struct.unpack_from("<H", d, 6)[0]
    while i + 12 <= len(d):
        n = struct.unpack_from("<I", d, i)[0]; out.append(d[i + 12:i + 12 + n]); i += 12 + n
else:
    at = [m.start() for m in re.finditer(b"\0\0\1", d)] + [len(d)]; out, seen = [b""], False
    for a, b in zip(at, at[1:]):
        kind = d[a + 3] & 31; slice_ = kind in (1, 5); first = slice_ and d[a + 4] & 0x80
        if seen and (first or kind in (6, 7, 8, 9)): out.append(b""); seen = False
        out[-1] += b"\0" + d[a:b]; seen |= bool(slice_)
open(sys.argv[2], "wb").write(b"".join(struct.pack("<I", len(p)) + p for p in out)); print(sys.argv[2].split("/")[-1], len(out), "pieces")
