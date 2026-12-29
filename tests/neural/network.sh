#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -e; cd "$(dirname "$0")"; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; N=../../neural
c++ -std=c++20 -O1 -g -Wall -DPRETEND -fsanitize=address,undefined -fno-sanitize-recover=undefined network.cpp $N/network.cpp $N/trial.cpp $N/program.cpp $N/engine.cpp -o "$T/t"
for i in 1 2 3 4; do ( "$T/t" "${1:-4000}" $i > "$T/$i" 2>&1 || true ) & done; wait
cat "$T/1"; for i in 2 3 4; do tail -2 "$T/$i"; done; [ "$(cat "$T"/[1-4] | grep -c ^PASS)" = 4 ]
