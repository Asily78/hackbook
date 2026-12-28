# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes our two test models. python3 models.py FOLDER"""
import random, struct, sys
from pathlib import Path
HEAD = 'program(1.0)\n{\n    func main<ios18>(tensor<fp16, [1, C, H, W]> x) {\n'	# No buildInfo: the driver refuses the note that it leaves in the program
def model(d, c, h, w, body, last, weights=b"", names=()):
    d.mkdir(parents=True, exist_ok=True)
    shape = f"[1, {c}, {h}, {w}]"
    (d / "model.mil").write_text(HEAD.replace("[1, C, H, W]", shape) + body.replace("SHAPE", shape) + f"    }} -> ({last});\n}}\n")
    if weights:
        (d / "weights").mkdir(exist_ok=True)
        (d / "weights/weight.bin").write_bytes(struct.pack("<2I56x", 1, 2) + struct.pack("<2I2Q40x", 0xDEADBEEF, 1, len(weights), 128) + weights)
    r, data = 5, []	# The same numbers as in system/chips.c
    for _ in range(c * h * w):
        r = (r * 1103515245 + 12345) & 0xFFFFFFFF
        data.append(struct.pack("<e", ((r >> 16 & 2047) - 1024) / 256))
    (d / "input.bin").write_bytes(b"".join(data))
root = Path(sys.argv[1])
model(root / "exact", 16, 1, 64, '        tensor<fp16, SHAPE> r = relu(x = x)[name = tensor<string, []>("r")];\n        tensor<fp16, SHAPE> y = add(x = r, y = x)[name = tensor<string, []>("y")];\n', "y")
C, S, N = 512, 64, 32
r = random.Random(7)
weights = b"".join(struct.pack("<e", r.uniform(-1, 1) * 0.105) for _ in range(C * C))
body = f'''        tensor<string, []> pt = const()[name = tensor<string, []>("pt"), val = tensor<string, []>("valid")];
        tensor<int32, [2]> st = const()[name = tensor<string, []>("st"), val = tensor<int32, [2]>([1, 1])];
        tensor<int32, [4]> pd = const()[name = tensor<string, []>("pd"), val = tensor<int32, [4]>([0, 0, 0, 0])];
        tensor<int32, [2]> dl = const()[name = tensor<string, []>("dl"), val = tensor<int32, [2]>([1, 1])];
        tensor<int32, []> gr = const()[name = tensor<string, []>("gr"), val = tensor<int32, []>(1)];
        tensor<fp16, [{C}, {C}, 1, 1]> w = const()[name = tensor<string, []>("w"), val = tensor<fp16, [{C}, {C}, 1, 1]>(BLOBFILE(path = tensor<string, []>("@model_path/weights/weight.bin"), offset = tensor<uint64, []>(64)))];
'''
x = "x"
for i in range(N):
    body += f'        tensor<fp16, SHAPE> c{i} = conv(dilations = dl, groups = gr, pad = pd, pad_type = pt, strides = st, weight = w, x = {x})[name = tensor<string, []>("c{i}")];\n        tensor<fp16, SHAPE> r{i} = relu(x = c{i})[name = tensor<string, []>("r{i}")];\n'
    x = f"r{i}"
model(root / "speed", C, S, S, body, x, weights)
print("operations per run", 2 * C * C * S * S * N / 1e9, "billion")
