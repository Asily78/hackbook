#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# Draws every picture of the website again. all.sh WORK, a folder with the pictures of the running system: g_plain, g_keyboard, g_updates and g_settings.png. Any second word leaves the first scene as it is
set -e
here=${0:A:h}; w=${1:A}; out=${here:h}/pictures; mkdir -p $out/hero; cd $w
swiftc -O $here/render.swift -o render & swiftc -O $here/flat.swift -o flat & wait
./flat keys letters.png ${here:h}/../setup/art/GoogleSansFlex.ttf
one() { ./render $2 $1.png $3 $4 $5 g_$6.png letters.png $7; cwebp -quiet -q ${8:-80} $1.png -o $out/$1.webp }	# one NAME SCENE W H SAMPLES SCREEN [TIME] [QUALITY]
[ -n "$2" ] || for i in {0..35}; do n=$(printf %02d $i); one h$n hero 1440 810 260 plain $((i / 35.0)) 68; mv $out/h$n.webp $out/hero/$n.webp; done
one keys keys 1200 800 420 plain; one edge edge 1200 800 420 plain; one turn turn 1200 800 420 settings
for s in corner pad eye night; do one $s $s 1680 945 380 plain; done
one half half 1660 1080 380 keyboard; one ports ports 1660 1080 380 plain
swiftc -O -wmo -parse-as-library -swift-version 5 -target arm64-apple-macos14 ${here:h}/../setup/{Look,Guide}.swift $here/guide.swift -o guide; ./guide ${here:h}/../setup/art/GoogleSansFlex.ttf $out/guide.mp4
one all all 2200 1238 420 plain; one imac imac 1200 800 420 plain; one small small 1200 800 420 plain
one desk desk 2200 1238 260 keyboard
for s in plain keyboard updates settings; do one front-$s front 1600 1000 340 $s; cwebp -quiet -q 82 -resize 1600 0 g_$s.png -o $out/screen-$s.webp; done
