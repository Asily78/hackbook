# SPDX-License-Identifier: GPL-3.0-or-later
"""An update for tests/mac: the parts of now under another version, and what must be refused. python3 tests/update.py OUT VERSION"""
import io, os, subprocess, sys, tarfile
from pathlib import Path
R, out, version = Path(__file__).resolve().parents[1], Path(sys.argv[1]), sys.argv[2]
out.mkdir(parents=True, exist_ok=True); tar = out / "own.tar"
with tarfile.open(R / "work/parts/own.tar") as a, tarfile.open(tar, "w", format=tarfile.PAX_FORMAT) as b:
    for m in a:
        d = a.extractfile(m).read() if m.isreg() else None
        if m.name == "vendor/etc/own/version": d = (version + "\n").encode()
        if m.name == "vendor/app/MyMac/MyMac.apk": d = (R / "work/own/MyMac.apk").read_bytes()
        if d is not None: m.size = len(d)
        b.addfile(m, io.BytesIO(d) if d is not None else None)
(out / "notes.txt").write_text("Video no longer restarts the Mac\nSound and camera\n")
subprocess.run([sys.executable, R / "setup/update.py", out, out / "notes.txt", "--test"], check=True, env={**os.environ, "OWN_TAR": str(tar)})
tar.unlink()
