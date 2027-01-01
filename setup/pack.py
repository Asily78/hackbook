# SPDX-License-Identifier: GPL-3.0-or-later
"""Puts what Setup installs into one folder and writes down the checksums. python3 pack.py OUT
The parts come from system/build.sh and loader/build.sh. Nothing in them is from Google's image or from Apple."""
import hashlib, json, os, shutil, subprocess, sys, tarfile, tempfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
PARTS, OUT = HERE.parent / "work/parts", Path(sys.argv[1])
VERSION = (HERE.parent / "VERSION").read_text().strip()
GOOGLE = json.loads((HERE / "google.json").read_text())  # The recovery image, and where the parts of Android are in it
TRIED = ["J813", "J815"]
BOARDS = [*TRIED, "J704", "J714S", "J714C", "J716S", "J716C"]  # See Kinds.swift. The ones after the tried ones need the user's consent
NAMES = ("Image", "cmdline", "first.img", "make.json", "own.tar", "stage2.bin", "start.z", *(b.lower() + ".dtb" for b in BOARDS))

OUT.mkdir(parents=True)
for n in NAMES:
    shutil.copyfile(PARTS / n, OUT / n)
if "vendor/etc/own/test.sh" in tarfile.open(OUT / "own.tar").getnames():
    if "--test" not in sys.argv: sys.exit("These parts are for the virtual machine. Run system/build.sh without QEMU.")
with tempfile.TemporaryDirectory() as t:  # An empty file system for Android's notes about its own disk
    f = Path(t) / "metadata"
    f.touch(); os.truncate(f, 64 << 20)
    subprocess.run(["/opt/homebrew/opt/e2fsprogs/sbin/mke2fs", "-q", "-F", "-t", "ext4", "-b", "4096", "-I", "256", "-m", "0", "-L", "metadata", f], check=True)
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    (OUT / "metadata.z").write_bytes(c.compress(f.read_bytes()) + c.flush())
files = {p.name: {"sum": hashlib.sha256(p.read_bytes()).hexdigest(), "size": p.stat().st_size} for p in sorted(OUT.iterdir())}
pack = {"boards": BOARDS, "tried": TRIED, "builds": ["26C5035r"], "version": VERSION, "files": files, "google": GOOGLE}
(OUT / "pack.json").write_text(json.dumps(pack, indent=1) + "\n")
print(len(files), "parts,", sum(f["size"] for f in files.values()) >> 20, "MB")
