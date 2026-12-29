# SPDX-License-Identifier: GPL-3.0-or-later
"""The sum of what is in an archive: the servers pack the same files a little differently each time. sum.py FILE [SUM]"""
import hashlib, sys, tarfile

if sys.argv[1].endswith(".tar.gz"):
    lines = []
    with tarfile.open(sys.argv[1], "r|gz") as t:
        for m in t:
            what = hashlib.sha256(t.extractfile(m).read()).hexdigest() if m.isreg() else m.linkname
            lines.append(f"{m.name.rstrip('/')}\0{m.type.decode()}\0{m.mode & 0o111:o}\0{what}\n")
    s = hashlib.sha256("".join(sorted(lines)).encode()).hexdigest()
else:
    with open(sys.argv[1], "rb") as f: s = hashlib.file_digest(f, "sha256").hexdigest()
if len(sys.argv) < 3: print(s)
elif s != sys.argv[2]: sys.exit(f"{sys.argv[1]} is not the file that it should be ({s}). Delete it and try again")
