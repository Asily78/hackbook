"""The name on the black screen of the start.
logo.py small DIR      the three pictures the second stage is built with: hackbook_48, _128 and _256.bin
logo.py wide FILE OUT  puts the name into the first stage as it was released. Its pictures are gzip data behind a small table (size,
                       begin, end). The file keeps its length: what the new picture does not need is filled with a comment
                       in the gzip header."""
import gzip, struct, sys, zlib
from pathlib import Path
from PIL import Image

NAME = Path(__file__).resolve().parents[1] / "art/hackbook.png"
WIDE = {256: 800, 128: 400}  # height: width


def draw(w, h, part=0.86):
    """White on black, RGBA. Seven steps of light are enough for smooth edges and pack well."""
    name = Image.open(NAME).convert("L")
    k = min(w * part / name.width, h * 0.6 / name.height)
    small, out = name.resize((round(name.width * k), round(name.height * k)), Image.LANCZOS), Image.new("L", (w, h))
    out.paste(small, ((w - small.width) // 2, (h - small.height) // 2))
    return b"".join(bytes((v, v, v, 255)) for v in ((x * 6 + 127) // 255 * 255 // 6 for x in out.tobytes()))


def tables(d):
    """Where the pictures are: {height: (table, begin, end)}. The table may count from another place than the file does."""
    out, p = {}, -1
    while (p := d.find(b"\x1f\x8b\x08", p + 1)) >= 0:
        z = zlib.decompressobj(31)
        try:
            raw = z.decompress(d[p:p + (1 << 16)], 1 << 20)
        except zlib.error:
            continue
        size = min(1 << 16, len(d) - p) - len(z.unused_data)
        for h in WIDE if z.eof else ():
            for w in (h, WIDE[h]):
                at = -1
                while 4 * w * h == len(raw) and (at := d.find(struct.pack("<II", w, h), at + 1)) >= 0:
                    a, b = struct.unpack_from("<QQ", d, at + 8)
                    if at % 8 == 0 and b - a == size:
                        assert h not in out, "two pictures of one size"
                        out[h] = at - 8, p, p + size
    return out


def packed(raw, room):
    best = min((z.compress(raw) + z.flush() for z in (zlib.compressobj(9, 8, -15, m, s) for s in range(4) for m in range(5, 10))), key=len)
    spare = room - 18 - len(best) - 1
    if spare < 0:
        sys.exit(f"The picture is {-spare} bytes too big.")
    d = b"\x1f\x8b\x08\x10\0\0\0\0\2\3" + b" " * spare + b"\0" + best + struct.pack("<II", zlib.crc32(raw), len(raw))
    assert len(d) == room and gzip.decompress(d) == raw
    return d


def wide(d):
    found, out = tables(d), bytearray(d)
    assert set(found) == set(WIDE), "this file has no such pictures"
    for h, (at, a, b) in found.items():
        out[a:b] = packed(draw(WIDE[h], h), b - a)
        out[at + 8:at + 16] = struct.pack("<II", WIDE[h], h)
    return bytes(out)


if sys.argv[1] == "small":
    for n in (48, 128, 256):
        Path(sys.argv[2], f"hackbook_{n}.bin").write_bytes(draw(WIDE.get(n, n), n))
else:
    d = Path(sys.argv[2]).read_bytes()
    if sys.argv[2].endswith(".z"):
        d = zlib.decompress(d, -15)
    d = wide(d)
    if sys.argv[3].endswith(".z"):
        z = zlib.compressobj(9, 8, -15)
        d = z.compress(d) + z.flush()
    Path(sys.argv[3]).write_bytes(d)
