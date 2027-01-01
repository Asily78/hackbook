#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Gets the reports people sent. sh read.sh KEYFILE FOLDER   (Each one is unpacked into its own folder; delete with DELETE=1)
set -eu
at=https://report.hackbook-report.workers.dev/ key=$1 to=$2
ask() { printf 'header = "Authorization: Bearer %s"\n' "$(cat "$key")" | curl -sSf -m 60 -K - "$@"; }
mkdir -p "$to"
ask "$at" | while IFS= read -r n; do
  [ -n "$n" ] || continue
  case $n in *[!0-9A-Za-z.\ -]*) echo "strange name, left alone"; continue;; esac
  u=$at$(printf %s "$n" | sed 's/ /%20/g')
  [ -d "$to/$n" ] || ask "$u" | python3 -I -c '
import json, os, re, sys, zlib
z = zlib.decompressobj(-15); d = json.loads(z.decompress(sys.stdin.buffer.read(), 64 << 20)); to = sys.argv[1]; os.makedirs(to)
for name, text in d.pop("files").items():
    if re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9 .-]{0,60}", name): open(os.path.join(to, name), "w").write(str(text))
open(os.path.join(to, "about.json"), "w").write(json.dumps(d, indent=1))' "$to/$n"
  [ -z "${DELETE:-}" ] || ask -X DELETE "$u" > /dev/null
  echo "$n"
done
