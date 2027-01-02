# SPDX-License-Identifier: GPL-3.0-or-later
"""Every Mac that Setup offers: is there a driver in the kernel, or in our list, for each part that it cannot do without? models.py [-v]"""
import functools, re, struct, sys
from pathlib import Path
home = Path(__file__).resolve().parent.parent
work = home / "work"
def tree(b):
    """Path and properties of each part"""
    at, words = struct.unpack(">II", b[8:16])
    way, off = [], []
    while True:
        kind, = struct.unpack(">I", b[at:at + 4]); at += 4
        if kind == 1:
            end = b.index(0, at); way.append((b[at:end].decode(), {})); off.append(way[-1]); at = (end + 4) & ~3
        elif kind == 2: way.pop()
        elif kind == 3:
            n, s = struct.unpack(">II", b[at:at + 8]); at += 8
            end = b.index(0, words + s); way[-1][1][b[words + s:end].decode()] = b[at:at + n]; at = (at + n + 3) & ~3
        elif kind == 9: break
    return [p for _, p in off]	# Also the ones that are switched off: the loader switches on the disk, the display and the graphics
kernel = set(re.findall(rb"\0([a-z][\w,.]*[,-][\w.,-]+)(?=\0)", (work / "parts/Image").read_bytes()))  # All names of parts in it
ours, pci = {}, []
for l in (work / "rd/mods/order").read_text().splitlines():
    n, _, names = l.split("\t")
    for a in names.split():
        if a.startswith("of:") and "C" in a: ours.setdefault(a[a.index("C") + 1:].rstrip("*").rstrip("C"), n)
        elif a.startswith("pci:"): pci.append((re.compile(re.escape(a).replace(r"\*", ".*")), n))
@functools.cache
def driver(c):
    if (m := re.fullmatch(r"pci(\w{4}),(\w{4})", c)):
        a = f"pci:v0000{m[1]}d0000{m[2]}sv00000000sd00000000bc02sc80i00".upper().replace("PCI:V", "pci:v").replace("D0000", "d0000", 1).replace("SV0", "sv0").replace("SD0", "sd0").replace("BC02SC80I00", "bc02sc80i00")
        return next((n for r, n in pci if r.fullmatch(a)), None)
    return ours.get(c) or ("kernel" if c.encode() in kernel else None)
NEED = {"disk": "nvme-ans", "disk memory": r"apple,.*sart", "USB": "dwc3", "radio's bus": r"apple,.*-pcie$|^pci-host-ecam-generic$", "system controller": r"apple,.*smc$", "interrupts": r"apple,.*aic", "addresses": r"apple,.*dart", "pins": "pinctrl", "clock speed": "cpufreq", "display": r"^apple,(.*-)?dcp(ext)?$|^simple-framebuffer$", "graphics": r"apple,agx", "power": "pmgr-pwrstate", "watchdog": r"apple,.*-wdt"}
kinds = re.findall(r'^ *Kind\("(\w+)", "([^"]+)", (\d+), "(\w+)", (.*)\),$', (home / "setup/Kinds.swift").read_text(), re.M)
bad, loose = [], {}
for board, name, size, soc, radio in kinds:
    parts = tree((work / f"parts/{board.lower()}.dtb").read_bytes())
    words = lambda p, k="compatible": p.get(k, b"").rstrip(b"\0").decode("latin1").split("\0")
    if f"apple,{board.lower()}" not in words(parts[0]) or f"apple,{soc.lower()[:5]}" not in words(parts[0]): bad.append((name, "another Mac's tree", words(parts[0])))
    have = {}
    for p in parts:
        cs = [c for c in words(p) if c]
        if not cs: continue
        d = next((x for x in map(driver, cs) if x), None)
        if not d: loose.setdefault(cs[0], set()).add(board)
        for what, like in NEED.items():
            if any(re.search(like, c) for c in cs): have.setdefault(what, []).append(d)
        if cs[0].startswith("pci"): have.setdefault("radio", []).append(d)
        if re.search("spi-hid|dockchannel-hid|-mtp-hid", " ".join(cs)): have.setdefault("keyboard", []).append(d)
    for what in [*NEED, *(["keyboard"] if int(size) else []), *(["radio"] if radio != ".other" else [])]:
        if not any(have.get(what, [])): bad.append((name, what, "no driver" if what in have else "not in the tree"))
    if "-v" in sys.argv: print(f"{board:6} {name:42}", " ".join(f"{k.replace(' ', '-')}:{next((d for d in v if d), '-')}" for k, v in have.items() if k in ("radio", "keyboard", "graphics", "display")))
if "-v" in sys.argv:
    for c, b in sorted(loose.items(), key=lambda x: -len(x[1])): print(len(b), c)
for b in bad: print("FAIL", *b)
print("FAIL" if bad else "PASS", len(kinds), "Macs")
sys.exit(bool(bad))
