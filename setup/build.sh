#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds "Hackbook Setup.app". sh build.sh OUT [--test]   Needs erofs-utils, lz4, xz and e2fsprogs from Homebrew, and the parts from ../system/build.sh
set -eu
cd "$(dirname "$0")"; app="$1/Hackbook Setup.app"; c="$app/Contents"; r="$c/Resources"
[ ! -e "$app" ] || { echo "$app is already there"; exit 1; }
mkdir -p "$c/MacOS" "$r/Licenses"
swiftc -O -parse-as-library -swift-version 5 -target arm64-apple-macos14 Core.swift Kinds.swift Broadcom.swift Disk.swift Own.swift Startup.swift Apple.swift Job.swift Speakers.swift System.swift Sent.swift Look.swift Guide.swift Setup.swift -o "$c/MacOS/Hackbook Setup" 2>&1 | { grep -E "error:|swift:.*warning:" || true; } &
sh finish/build.sh "$r/hackbook.app" &
sh tools.sh "$r/Tools" &
python3 pack.py "$r/Parts" ${2:-} &
wait
cp art/GoogleSansFlex.ttf art/icon.icns "$r/"
cp ../LICENSE ../NOTICE "$r/Licenses/"; cp ../licenses/* "$r/Licenses/"
cat > "$c/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>io.github.asily78.hackbook.setup</string>
<key>CFBundleName</key><string>Hackbook Setup</string>
<key>CFBundleExecutable</key><string>Hackbook Setup</string>
<key>CFBundleIconFile</key><string>icon</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$(cat ../VERSION)</string>
<key>LSMinimumSystemVersion</key><string>14.0</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
plutil -lint -s "$c/Info.plist" "$r/hackbook.app/Contents/Info.plist"
[ -x "$c/MacOS/Hackbook Setup" ] && [ -f "$r/Parts/pack.json" ] && [ -x "$r/Tools/mkfs.erofs" ] && [ -x "$r/hackbook.app/Contents/MacOS/hackbook" ] || { echo "a part of the app is missing"; exit 1; }
codesign -fs - "$app" 2>/dev/null
codesign --verify --strict --deep "$app"
du -sh "$app"
