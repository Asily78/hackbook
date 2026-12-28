#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# own-speaker for Android, and the program that makes its settings on macOS
set -e; cd "$(dirname "$0")"; W=$(cd ../work && pwd -P)
export RUSTC_BOOTSTRAP=1 CARGO_TARGET_DIR=$W/speakers
RUSTFLAGS="-Clinker-flavor=gcc --remap-path-prefix=$PWD=speakers --remap-path-prefix=$HOME=home" CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER=$PWD/link.sh cargo build --release --offline -Zbuild-std=std,panic_abort --target aarch64-linux-android -p own-speaker
mkdir -p "$W/own/speaker"; cp "$W/speakers/aarch64-linux-android/release/own-speaker" "$W/own/speaker/own-speaker"
