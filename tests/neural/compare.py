# SPDX-License-Identifier: GPL-3.0-or-later
"""Lets the macOS of this Mac compile small networks and compares each register and the weights with those of our own generator.
python3 compare.py WORKFOLDER [NAME]"""
import random, struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import program
here, work = Path(__file__).resolve().parent, Path(sys.argv[1]).resolve()
work.mkdir(parents=True, exist_ok=True)

def registers(b):
    surfaces, s, *_ = program.read(b)
    out, at = [], 16
    while at < len(s):
        w = struct.unpack_from("<I", s, at)[0] >> 16 & 0x7FF
        if not w: at += 16; continue
        head, r, p, end = struct.unpack_from("<9I", s, at), {}, at + 36, at + 4 * w
        while p < end:
            h, = struct.unpack_from("<I", s, p); base = h & 0x7FFF
            if h >> 31: regs, tag = [base] + [base + 1 + i for i in range(16) if h >> 15 + i & 1], None
            else: regs, tag = [base + i for i in range((h >> 15 & 63) + 1)], h >> 23 & 63 if h >> 29 & 1 else None
            for i, reg in enumerate(regs): r[4 * reg] = (struct.unpack_from("<I", s, p + 4 + 4 * i)[0], tag)
            p += 4 + 4 * len(regs)
        out.append((head, r)); at = end + 15 & ~15
    kernel = b""; a = 32
    for _ in range(struct.unpack_from("<I", b, 16)[0]):
        kind, size = struct.unpack_from("<2I", b, a)
        if kind == 0x19 and program.text(b, a + 8, 16).startswith("__KERN"):
            f, n = struct.unpack_from("<2Q", b, a + 40); kernel = b[f:f + n]
        a += size
    return out, kernel

def const(t, name, value): return f'        {t} {name} = const()[name = tensor<string, []>("{name}"), val = {t}({value})];\n'
def ints(name, v): return const(f"tensor<int32, [{len(v)}]>", name, v)
def word(name, v): return const("tensor<string, []>", name, f'"{v}"')
AFTER = {0: "", 1: "relu", 2: "relu6", 4: "sigmoid", 5: "tanh"}
def tensor(*d): return f"tensor<fp16, [1, {', '.join(map(str, d))}]>"

def compile(name, inputs, body, last, weights):
    d = work / name; d.mkdir(exist_ok=True); (d / "weights").mkdir(exist_ok=True)
    (d / "model.mil").write_text("program(1.0)\n{\n    func main<ios18>(" + ", ".join(f"{t} {n}" for t, n in inputs) + ") {\n" + body + f"    }} -> ({last});\n}}\n")
    blob = struct.pack("<2I56x", 2, 2)
    for w in weights: blob += struct.pack("<2I2Q40x", 0xDEADBEEF, 1, len(w), len(blob) + 64) + w + bytes(-len(w) % 64)
    (d / "weights/weight.bin").write_bytes(blob)
    r = subprocess.run([work / "neural", "compile", d], capture_output=True, text=True)
    return (d / "model.hwx").read_bytes() if (d / "model.hwx").exists() and not r.returncode else sys.exit(f"{name}: macOS says {r.stdout} {r.stderr}")

DEFAULT = {0x0c: 16, 0x1c: 16, 0x24: 1, 0x28: 0x5000A041, 0x40: 3, 0x44: 9, 0x4D18: 64, 0x5110: 64, 0x5908: 0xE0} | {0x55A0 + 4 * i: 64 for i in range(16)}	# macOS leaves these out
FREE = {0x4110, 0x4114, 0x4118, 0x411C, 0x4120, 0x4124, 0x4128, 0x412C, 0x4130, 0x4134, 0x414C, 0x4150, 0x4154, 0x4158, 0x415C}	# Where it lies inside: macOS leaves gaps

def show(name, a, own):
    ra, ka = registers(a); ro, ko = registers(own); bad = 0
    print(f"{name}: tasks {len(ra)} / {len(ro)}")
    for i, ((ha, x), (ho, y)) in enumerate(zip(ra, ro)):
        for k, (p, q) in enumerate(zip(ha, ho)):
            if p != q and k > 1: print(f"   head {k}: macOS {p:#x} own {q:#x}")
        for r in sorted(x.keys() | y.keys()):
            p, q = x.get(r), y.get(r)
            if p is None: p = (DEFAULT.get(r, 0), None)
            if q is None: q = (0, None)
            if p == q or r in FREE and p[0] >= q[0] and p[0] < q[0] * 1.05 + 128: continue
            if p != q and not (p is None and q[0] == 0 or q is None and p[0] == 0):
                bad += 1; print(f"   {i} {r:#06x}: macOS {hex(p[0]) if p else '-':>12} {p[1] if p and p[1] is not None else ''}  own {hex(q[0]) if q else '-':>12} {q[1] if q and q[1] is not None else ''}")
    ka = ka[:len(ko)] + ka[len(ko):].rstrip(b'\0')
    if ka != ko:
        n = next((i for i, (p, q) in enumerate(zip(ka, ko)) if p != q), min(len(ka), len(ko)))
        print(f"   weights differ: {len(ka)} / {len(ko)} bytes, first at {n:#x}")
    elif ka: print(f"   weights the same ({len(ka)} bytes)")
    return bad

def tiling(b):
    r = registers(b)[0][0][1]; g = lambda a: r.get(a, (0,))[0]
    c, t = g(0x3c), r.get(0x40, (3,))[0]
    f, fat = c >> 19 & 7, t >> 3 & 1
    return ",".join(map(str, (f + fat + (t >> 4 & 3), f, fat, t & 7, c >> 8 & 7, c >> 16 & 7, g(0x34))))

def conv(name, c, h, w, o, kh, kw, sy, sx, pads, dw=0, bias=1, after=0, same=False):
    r = random.Random(name); lines = 1 if dw else c; n = o * lines * kh * kw
    ws = struct.pack(f"<{n}e", *(r.uniform(-1, 1) for _ in range(n))); bs = struct.pack(f"<{o}e", *(r.uniform(-1, 1) for _ in range(o)))
    top, left, bottom, right = pads
    ho, wo = (h + top + bottom - kh) // sy + 1, (w + left + right - kw) // sx + 1
    body = word("pt", "custom") + ints("st", [sy, sx]) + ints("pd", [top, bottom, left, right]) + ints("dl", [1, 1]) + const("tensor<int32, []>", "gr", c if dw else 1)
    blob = lambda t, name, at: f'        {t} {name} = const()[name = tensor<string, []>("{name}"), val = {t}(BLOBFILE(path = tensor<string, []>("@model_path/weights/weight.bin"), offset = tensor<uint64, []>({at})))];\n'
    body += blob(f"tensor<fp16, [{o}, {lines}, {kh}, {kw}]>", "wt", 64)
    if bias: body += blob(f"tensor<fp16, [{o}]>", "bs", 128 + len(ws) + -len(ws) % 64)
    body += f'        {tensor(o, ho, wo)} y = conv({"bias = bs, " if bias else ""}dilations = dl, groups = gr, pad = pd, pad_type = pt, strides = st, weight = wt, x = x)[name = tensor<string, []>("y")];\n'
    if after: body += f'        {tensor(o, ho, wo)} z = {AFTER[after]}(x = y)[name = tensor<string, []>("z")];\n'
    a = compile(name, [(tensor(c, h, w), "x")], body, "z" if after else "y", [ws, bs])
    (work / name / "raw").write_bytes(ws + bs)
    own(name, a, ["conv", c, h, w, o, kh, kw, sy, sx, *pads, dw, bias, after, work / name / "raw", tiling(a)])

def own(name, a, args):
    p = work / name / "own.hwx"
    p.unlink(missing_ok=True)
    r = subprocess.run([work / "own", *map(str, args), p], capture_output=True, text=True)
    if not p.exists(): print(name, "own generator:", r.stdout, r.stderr); return
    b = p.read_bytes(); show(name, a, b)
    for i, t in enumerate(program.make(b).values()):
        if Path(f"{p}.{i}").read_bytes() != t: print("   table", i, "is not the same as that of program.py")

def simple(name, dims, out, text, args, second=None, extra=""):
    inputs = [(tensor(*dims), "x")] + ([(tensor(*second), "z")] if second else [])
    own(name, compile(name, inputs, extra + f'        {tensor(*out)} y = {text}[name = tensor<string, []>("y")];\n', "y", [bytes(64)]), [args[0], *dims, *args[1:], "-", "-"])

if __name__ == "__main__":
    import os
    if "READY" not in os.environ: subprocess.run(["/usr/bin/clang", "-fobjc-arc", "-O2", "-arch", "arm64", "-framework", "Foundation", "-framework", "IOSurface", str(here / "neural.m"), "-o", str(work / "neural")], check=True)
    if "READY" not in os.environ: subprocess.run(["/usr/bin/clang++", "-std=c++20", "-O2", str(here / "own.cpp"), str(here / "../../neural/program.cpp"), "-o", str(work / "own")], check=True)
    f = const("tensor<fp16, []>", "k", "0.75"); g = const("tensor<bool, []>", "kd", "true") + ints("ax", [2, 3])
    pool = lambda k, s, p: word("pt", "custom") + ints("ks", k) + ints("st", s) + ints("pd", p) + const("tensor<bool, []>", "cm", "false") + const("tensor<bool, []>", "ex", "true")
    tests = {
        "one": lambda n: conv(n, 32, 16, 16, 64, 1, 1, 1, 1, (0, 0, 0, 0)),
        "one_relu": lambda n: conv(n, 32, 16, 16, 64, 1, 1, 1, 1, (0, 0, 0, 0), after=1),
        "one_relu6": lambda n: conv(n, 32, 16, 16, 64, 1, 1, 1, 1, (0, 0, 0, 0), after=2),
        "full": lambda n: conv(n, 256, 1, 1, 100, 1, 1, 1, 1, (0, 0, 0, 0)),
        "three": lambda n: conv(n, 16, 32, 32, 24, 3, 3, 1, 1, (1, 1, 1, 1)),
        "three_wide": lambda n: conv(n, 16, 100, 90, 24, 3, 3, 1, 1, (1, 1, 1, 1)),
        "three_two": lambda n: conv(n, 3, 224, 224, 32, 3, 3, 2, 2, (0, 0, 1, 1)),
        "three_two_same": lambda n: conv(n, 8, 65, 65, 16, 3, 3, 2, 2, (1, 1, 1, 1)),
        "deep": lambda n: conv(n, 32, 28, 28, 32, 3, 3, 1, 1, (1, 1, 1, 1), dw=1),
        "deep_two": lambda n: conv(n, 32, 28, 28, 32, 3, 3, 2, 2, (0, 0, 1, 1), dw=1),
        "deep_five": lambda n: conv(n, 48, 28, 28, 48, 5, 5, 1, 1, (2, 2, 2, 2), dw=1, bias=0),
        "five_two": lambda n: conv(n, 8, 33, 40, 16, 5, 5, 2, 2, (2, 2, 2, 2)),
        "one_odd": lambda n: conv(n, 24, 40, 40, 100, 1, 1, 1, 1, (0, 0, 0, 0)),
        "one_large": lambda n: conv(n, 512, 14, 14, 480, 1, 1, 1, 1, (0, 0, 0, 0), after=1),
        "one_huge": lambda n: conv(n, 960, 7, 7, 1280, 1, 1, 1, 1, (0, 0, 0, 0)),
        "three_odd": lambda n: conv(n, 10, 50, 70, 38, 3, 3, 1, 1, (1, 1, 1, 1)),
        "three_many": lambda n: conv(n, 64, 56, 56, 256, 3, 3, 1, 1, (1, 1, 1, 1), after=1),
        "three_no_edge": lambda n: conv(n, 32, 40, 300, 32, 3, 3, 1, 1, (0, 0, 0, 0)),
        "three_large": lambda n: conv(n, 32, 256, 640, 32, 3, 3, 1, 1, (1, 1, 1, 1)),
        "three_two_odd": lambda n: conv(n, 24, 113, 97, 50, 3, 3, 2, 2, (1, 1, 1, 1)),
        "seven_two": lambda n: conv(n, 3, 224, 224, 64, 7, 7, 2, 2, (3, 3, 3, 3)),
        "five": lambda n: conv(n, 16, 40, 40, 20, 5, 5, 1, 1, (2, 2, 2, 2)),
        "deep_large": lambda n: conv(n, 144, 112, 112, 144, 3, 3, 1, 1, (1, 1, 1, 1), dw=1, after=2),
        "deep_two_large": lambda n: conv(n, 96, 112, 112, 96, 3, 3, 2, 2, (0, 0, 1, 1), dw=1, after=2),
        "deep_five_two": lambda n: conv(n, 72, 56, 56, 72, 5, 5, 2, 2, (1, 1, 2, 2), dw=1),
        "to_one": lambda n: conv(n, 16, 40, 40, 1, 1, 1, 1, 1, (0, 0, 0, 0)),
        "relu": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "relu(x = x)", ["act", 1]),
        "sigmoid": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "sigmoid(x = x)", ["act", 4]),
        "tanh": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "tanh(x = x)", ["act", 5]),
        "add": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "add(x = x, y = z)", ["two", 16, 20, 20, 0], second=(16, 20, 20)),
        "sub": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "sub(x = x, y = z)", ["two", 16, 20, 20, 1], second=(16, 20, 20)),
        "mul_spread": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "mul(x = x, y = z)", ["two", 16, 1, 1, 2], second=(16, 1, 1)),
        "plus": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "add(x = x, y = k)", ["scalar", 1, 0.75], extra=f),
        "times": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "mul(x = x, y = k)", ["scalar", 0.75, 0], extra=f),
        "mean": lambda n: simple(n, (64, 7, 7), (64, 1, 1), "reduce_mean(axes = ax, keep_dims = kd, x = x)", ["mean"], extra=g),
        "max_pool": lambda n: simple(n, (16, 20, 20), (16, 10, 10), "max_pool(ceil_mode = cm, kernel_sizes = ks, pad = pd, pad_type = pt, strides = st, x = x)", ["pool", 2, 2, 2, 2, 0, 0, 0, 0, 1], extra=pool([2, 2], [2, 2], [0, 0, 0, 0])),
        "avg_pool": lambda n: simple(n, (16, 20, 20), (16, 20, 20), "avg_pool(ceil_mode = cm, exclude_padding_from_average = ex, kernel_sizes = ks, pad = pd, pad_type = pt, strides = st, x = x)", ["pool", 3, 3, 1, 1, 1, 1, 1, 1, 0], extra=pool([3, 3], [1, 1], [1, 1, 1, 1])),
    }
    if len(sys.argv) == 3 and sys.argv[2] in tests: tests[sys.argv[2]](sys.argv[2])
    else:
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(4) as e:
            for r in e.map(lambda n: subprocess.run([sys.executable, __file__, str(work), n], capture_output=True, text=True, env={"READY": "1", **__import__("os").environ}), sys.argv[2:] or tests): print(r.stdout + r.stderr, end="")
