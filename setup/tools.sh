#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The programs that Setup brings along: erofs-utils from Homebrew, and the speaker compiler. sh tools.sh OUT
set -eu
cd "$(dirname "$0")"; out=$1; work=../work
mkdir -p "$out"
e=$(brew --prefix erofs-utils)
cp "$e/bin/mkfs.erofs" "$e/bin/dump.erofs" "$e/bin/fsck.erofs" "$(brew --prefix lz4)/lib/liblz4.1.dylib" "$(brew --prefix xz)/lib/liblzma.5.dylib" "$out/"
speaker=$work/speakers/aarch64-apple-darwin/release/aurora-speaker-tuning
[ -f "$speaker" ] || (cd ../speakers && RUSTFLAGS="--remap-path-prefix=$PWD=speakers --remap-path-prefix=$HOME=home" CARGO_TARGET_DIR="$work/speakers" cargo build --release --offline -p aurora-speaker-tuning --target aarch64-apple-darwin)
cp "$speaker" "$out/"
chmod 755 "$out"/*
for l in liblz4.1.dylib liblzma.5.dylib; do
	install_name_tool -id "@executable_path/$l" "$out/$l" 2>/dev/null
	for p in mkfs.erofs dump.erofs fsck.erofs; do
		old=$(otool -L "$out/$p" | awk -v l="$l" 'index($1, l) { print $1 }')
		[ -z "$old" ] || install_name_tool -change "$old" "@executable_path/$l" "$out/$p" 2>/dev/null
	done
done
strip -x "$out/aurora-speaker-tuning" 2>/dev/null
codesign -fs - "$out"/* 2>/dev/null
if otool -L "$out"/* | grep -q /opt/; then echo "A program still needs Homebrew"; exit 1; fi
