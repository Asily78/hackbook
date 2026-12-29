#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# sh tests/camera/colors.sh
cd "$(dirname "$0")"; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
sed -n '/^static void colors/,/^}/p' ../../system/camera.c > "$t/colors.h"
cc -O2 -Wall -I"$t" -o "$t/colors" colors.c && "$t/colors"
