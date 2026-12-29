#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The decisions of system/own-sleep.sh with a pretend kernel: it asks for light sleep only, and leaves sleep out after two losses. sh tests/sleep.sh
cd "$(dirname "$0")/.."; t=$(mktemp -d); trap 'kill $p 2>/dev/null; rm -rf "$t"' EXIT; bad=0
mkdir -p "$t/power/suspend_stats" "$t/meta" "$t/mod/apple_sep"; b="$t/bin"; mkdir "$b"
printf '#!/bin/sh\ncat %s/prop\n' "$t" > "$b/getprop"; printf '#!/bin/sh\n:\n' > "$b/dmesg"; printf '#!/bin/sh\ncat; :\n' > "$b/md5sum"; chmod +x "$b"/*
sed -e "s#/metadata/#$t/meta/#g; s#/sys/power/#$t/power/#g; s#/sys/module/#$t/mod/#g; s#> /dev/kmsg#>> $t/log#; s#^screen() .*#screen() { [ -e $t/on ]; }#; s#while sleep 2;#while sleep 0.1;#; s#do sleep 86400#do exec sleep 86400#" system/own-sleep.sh > "$t/s.sh"
begin() { [ -z "$p" ] || { kill $p; wait $p; } 2>/dev/null; : > "$t/on"; echo "${1:-on}" > "$t/prop"; echo 0 > "$t/power/suspend_stats/success"; echo 0 > "$t/power/suspend_stats/fail"; echo "deep" > "$t/power/mem_sleep"
	PATH="$b:$PATH" sh "$t/s.sh" & p=$!; sleep 0.4; }
off() { rm "$t/on"; sleep 0.5; }
on() { : > "$t/on"; sleep 0.5; }
count() { echo "$2" > "$t/power/suspend_stats/$1"; sleep 0.4; }
is() { [ "$2" = "$3" ] || { echo "FAIL $1: $2, not $3"; bad=1; }; }
now() { cat "$t/meta/own-sleep/asleep" 2>/dev/null; }
level() { cat "$t/power/mem_sleep"; }
begin; off; is "the level" "$(level)" s2idle; is "the first sleep" "$(now)" light; count success 1; on; is "awake" "$(now)" ""
off; is "the second sleep" "$(now)" light; is "its level" "$(level)" s2idle; count success 2; on; off; is "the third" "$(now)" light; on
begin off; off; is "no display driver" "$(now) $(level)" "light s2idle"; on
# What a version with deep sleep left behind is no loss of the light one
echo deep > "$t/meta/own-sleep/asleep"; : > "$t/meta/own-sleep/light"; : > "$t/meta/own-sleep/nodeep"; begin; is "after deep sleep" "$(ls "$t/meta/own-sleep" | tr "\n" " ")" "id "
off; begin; is "lost once" "$(cat "$t/meta/own-sleep/lost")" 1; off; count success 1; on; is "a good sleep forgives" "$(ls "$t/meta/own-sleep" | tr "\n" " ")" "id "
off; begin; off; begin; is "left out" "$(tail -1 "$t/log" | sed 's/.*: //')" "left out"
[ $bad = 0 ] && echo PASS || { cat "$t/log"; exit 1; }
