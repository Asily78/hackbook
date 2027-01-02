#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds a test of Setup. sh build.sh NAME OUT
set -eu
cd "$(dirname "$0")"; s=../../setup
swiftc -O -DHKTEST -parse-as-library -swift-version 5 -target arm64-apple-macos14 $s/Core.swift $s/Kinds.swift $s/Broadcom.swift $s/Disk.swift $s/Own.swift $s/Startup.swift $s/Apple.swift $s/Job.swift $s/Speakers.swift $s/System.swift $s/Sent.swift standin.swift "$1.swift" -o "$2" 2>&1 | grep -E "error:|swift:.*warning:" || true
[ -x "$2" ]
