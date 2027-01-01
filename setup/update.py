# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes the three files the app My Mac looks for on the page of the newest release: the system as one image, update.txt
that describes it and update.sig. python3 update.py OUT [NOTES.txt] [--test]   (system/build.sh first; the notes: one per line)
Only our own layer is in it. The kernel and its first files stay, so it goes only with the kernels it names."""
import hashlib, os, subprocess, sys, tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
W, BIN, MOST = HERE.parent / "work", "/opt/homebrew/opt/erofs-utils/bin/", (192 << 20) - 4096
args = [a for a in sys.argv[1:] if a != "--test"]
out, tar = Path(args[0]), Path(os.environ.get("OWN_TAR", W / "parts/own.tar"))  # The tests bring their own
with tarfile.open(tar) as t:
    if "vendor/etc/own/test.sh" in t.getnames() and "--test" not in sys.argv: sys.exit("These parts are for the virtual machine. Run system/build.sh without QEMU.")
    version = t.extractfile("vendor/etc/own/version").read().decode().strip()
kernel = (W / "own/kernel").read_text().strip()
# Earlier kernels that the same layer runs on. Only add one when nothing in the layer needs what is new in the kernel
if "--test" not in sys.argv: kernel = " ".join(dict.fromkeys([kernel, *(l.split()[0] for l in (HERE / "kernels.txt").read_text().splitlines() if l.strip())]))
notes = [l.strip() for l in Path(args[1]).read_text().splitlines() if l.strip()] if len(args) > 1 else []
out.mkdir(parents=True, exist_ok=True)
image = out / f"hackbook-{version}.img"
image.unlink(missing_ok=True)
subprocess.run([BIN + "mkfs.erofs", "--quiet", "--tar=f", "-b4096", "-T1230768000", "-Uclear", "-zlz4", image, tar], check=True)
subprocess.run([BIN + "fsck.erofs", image], check=True, stdout=subprocess.DEVNULL)
b = image.read_bytes()
if len(b) > MOST: sys.exit("The update is larger than its place on the Mac.")
text = out / "update.txt"
text.write_text("".join(f"{l}\n" for l in (f"version {version}", f"kernels {kernel}", f"size {len(b)}", f"sum {hashlib.sha256(b).hexdigest()}", f"file {image.name}", *("note " + n for n in notes))))
subprocess.run(["/opt/homebrew/opt/openjdk/bin/java", HERE / "SignText.java", W / "apk/key.p12", text, out / "update.sig"], check=True)
print(image.name, len(b) >> 20, "MB, for the kernel", kernel)
