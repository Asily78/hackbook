#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the app for Recovery. sh build.sh OUT.app [more options for clang]
set -eu
cd "$(dirname "$0")"; app=$1; shift
rm -rf "$app"; mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources/en.lproj"
clang -fobjc-arc -Os -Wall -Wextra -Werror -target arm64-apple-macos13 "$@" Finish.m -framework Cocoa -framework CoreText -lutil -o "$app/Contents/MacOS/hackbook"
cp ../art/GoogleSansFlex.ttf ../art/icon.icns "$app/Contents/Resources/"
echo '"CFBundleDisplayName" = "Hackbook"; "CFBundleName" = "Hackbook";' > "$app/Contents/Resources/en.lproj/InfoPlist.strings"
cat > "$app/Contents/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>io.github.asily78.hackbook.finish</string>
<key>CFBundleName</key><string>Hackbook</string>
<key>CFBundleDisplayName</key><string>Hackbook</string>
<key>CFBundleExecutable</key><string>hackbook</string>
<key>CFBundleIconFile</key><string>icon</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>$(cat ../../VERSION)</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>
P
codesign -fs - "$app" 2>/dev/null
