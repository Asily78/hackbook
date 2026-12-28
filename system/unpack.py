# SPDX-License-Identifier: GPL-3.0-or-later
"""Takes the parts that the build needs out of two downloads.
unpack.py google ZIP OUT         the four partitions of the Googlebook image, as listed in setup/google.json
unpack.py apex ZIP OUT GBOS_VM   the packages of Android's virtual device, each one also unpacked"""
import hashlib, io, json, subprocess, sys, tempfile, zipfile
from pathlib import Path

what, source, out = sys.argv[1], sys.argv[2], Path(sys.argv[3])
BREW = Path("/opt/homebrew/opt")
PACKAGES = [f"com.android.hardware.{n}.apex" for n in ("boot", "gatekeeper.nonsecure", "graphics.composer.drm_hwcomposer", "keymint.rust_nonsecure", "memtrack", "security.secretkeeper", "usb")]
PACKAGES += [f"com.google.cf.{n}.apex" for n in ("gralloc", "vulkan")]


def google():
    out.mkdir(parents=True, exist_ok=True)
    parts = sorted(json.loads((Path(__file__).resolve().parents[1] / "setup/google.json").read_text())["images"], key=lambda i: i["offset"])
    z = zipfile.ZipFile(source)
    with z.open(z.infolist()[0]) as f:
        at = 0
        for i in parts:
            while at < i["offset"]:
                at += len(f.read(min(8 << 20, i["offset"] - at)))
            left, sum_ = i["size"], hashlib.sha256()
            with open(out / i["name"], "wb") as o:
                while left:
                    b = f.read(min(8 << 20, left))
                    if not b: sys.exit("The download is too short")
                    o.write(b); sum_.update(b); left -= len(b); at += len(b)
            if sum_.hexdigest() != i["sum"]: sys.exit(f"{i['name']} is damaged")
            print(i["name"])


def apex():
    sys.path.insert(0, sys.argv[4] + "/tools")
    from unpack_cuttlefish import super_partitions, unsparse
    new = out.with_name(out.name + ".new"); new.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=new) as t:
        t = Path(t)
        zipfile.ZipFile(source).extract("super.img", t); unsparse(t / "super.img", t / "raw")
        at = super_partitions(t / "raw")["vendor_a"]
        for n in PACKAGES:
            b = subprocess.check_output([BREW / "erofs-utils/bin/dump.erofs", f"--offset={at}", "--path=/apex/" + n, "--cat", t / "raw"])
            (new / n).write_bytes(b)
            image, folder = t / "image", new / n.removesuffix(".apex"); folder.mkdir()
            image.write_bytes(zipfile.ZipFile(io.BytesIO(b)).read("apex_payload.img"))
            if image.read_bytes()[1024:1028] == bytes.fromhex("e2e1f5e0"):
                subprocess.run([BREW / "erofs-utils/bin/fsck.erofs", f"--extract={folder}", "--overwrite", "--no-preserve", image], check=True, stdout=subprocess.DEVNULL)
            else:
                subprocess.run([BREW / "e2fsprogs/sbin/debugfs", "-R", f"rdump / {folder}", image], check=True, stderr=subprocess.DEVNULL)
    new.rename(out)


{"google": google, "apex": apex}[what]()
