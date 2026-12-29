#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# The decisions of system/own-sleep.sh with a pretend kernel: light sleep is the usual one, deep sleep only after a try that came
# back, and sleep is left out for one start after two losses in a row. What a sleep costs is noted. sh tests/sleep.sh
cd "$(dirname "$0")/.."; t=$(mktemp -d); trap 'kill $p 2>/dev/null; rm -rf "$t"' EXIT; bad=0
mkdir -p "$t/power/suspend_stats" "$t/meta" "$t/mod/apple_sep"; b="$t/bin"; mkdir "$b"
printf '#!/bin/sh\ncat %s/prop\n' "$t" > "$b/getprop"; printf '#!/bin/sh\necho "genpd: ps_one stays on"\n' > "$b/dmesg"; printf '#!/bin/sh\ncat; :\n' > "$b/md5sum"; chmod +x "$b"/*
mkdir -p "$t/bat" "$t/rtc" "$t/mod/apple_sleep/parameters"; echo 0 > "$t/mod/apple_sleep/parameters/idle_off"; echo Discharging > "$t/bat/status"; echo 4000000 > "$t/bat/charge_full"; echo 3000000 > "$t/bat/charge_now"
printf '#!/bin/sh\n[ $2 = SLEEP ] && rm -f %s/on || : > %s/on\n' "$t" "$t" > "$b/input"; printf '#!/bin/sh\ncat %s/clock 2>/dev/null || echo 1000\n' "$t" > "$b/date"; chmod +x "$b"/*
sed -e "s#B=/sys/class/power_supply/macsmc-battery#B=$t/bat#; s#/sys/class/rtc/rtc0/#$t/rtc/#; s#echo mem > /sys/power/state#sh $t/mem#; s#grep -q deep /sys/power/mem_sleep#true#; s#/metadata/#$t/meta/#g; s#/sys/power/#$t/power/#g; s#/sys/module/#$t/mod/#g; s#/sys/class/mem/null/uevent#$t/uevent#; s#; sleep 3##; s#> /dev/kmsg#>> $t/log#; s#^screen() .*#screen() { [ -e $t/on ]; }#; s#while sleep 2;#while sleep 0.1;#; s#do sleep 86400#do exec sleep 86400#" system/own-sleep.sh > "$t/s.sh"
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
echo deep > "$t/meta/own-sleep/asleep"; : > "$t/meta/own-sleep/light"; : > "$t/meta/own-sleep/nodeep"; begin; is "after deep sleep" "$(ls "$t/meta/own-sleep" | tr "\n" " ")" "deep id "
off; begin; is "lost once" "$(cat "$t/meta/own-sleep/lost")" 1; off; count success 1; on; is "a good sleep forgives" "$(ls "$t/meta/own-sleep" | tr "\n" " ")" "deep id "
off; begin; off; begin; is "left out" "$(tail -1 "$t/log" | sed 's/.*: //')" "left out for this start"; begin; off; is "the next start tries again" "$(now)" light; count success 1; on; is "and all is well" "$(cat "$t/meta/own-sleep/lost" 2>/dev/null)" ""
# What it costs: 20 mAh of 4000 in two hours. Not with a charger, and not for a short one
rm -rf "$t/meta"/*; begin; off; echo 8200 > "$t/clock"; echo 2980000 > "$t/bat/charge_now"; count success 1; on; is "the cost" "$(cat "$t/meta/own-sleep/last")" "7200 5 light"
off; echo 8500 > "$t/clock"; echo 2900000 > "$t/bat/charge_now"; on; is "a short sleep" "$(cat "$t/meta/own-sleep/last")" "7200 5 light"
off; echo 99000 > "$t/clock"; echo Charging > "$t/bat/status"; on; is "with a charger" "$(cat "$t/meta/own-sleep/last")" "7200 5 light"; echo Discharging > "$t/bat/status"
# The try: it comes back, the kernel refuses, there is no display driver, and the Mac is gone
deep() { cat "$t/meta/own-sleep/deep" 2>/dev/null; }
ask() { echo try > "$t/meta/own-sleep/deep"; sleep 1.5; }
rm -rf "$t/meta"/*; echo "echo 1 > $t/power/suspend_stats/success; cp $t/rtc/wakealarm $t/was; cat $t/mod/apple_sleep/parameters/observer_ms $t/mod/apple_sleep/parameters/idle_off > $t/saw" > "$t/mem"; begin; ask
is "a good try" "$(deep) $(level) $(now) $(cat "$t/was" "$t/saw" | tr '\n' ' ')$(cat "$t/rtc/wakealarm" "$t/mod/apple_sleep/parameters/observer_ms" | tr '\n' ' ')$(ls "$t/on" | wc -l | tr -d ' ')" "yes s2idle  +40 900 1 0 0 1"
off; is "deep from now on" "$(now) $(level)" "deep deep"; echo 2 > "$t/power/suspend_stats/success"; on; is "and back" "$(now) $(deep)" " yes"
off; count fail 3; is "refused, so light" "$(now) $(level) $(deep)" "light s2idle yes"; on
rm -rf "$t/meta"/*; echo "echo 1 > $t/power/suspend_stats/fail" > "$t/mem"; begin; ask; is "a refused try" "$(deep) $(level) $(now)" "refused s2idle "; off; is "stays light" "$(now)" light; on
rm -rf "$t/meta"/*; begin off; ask; is "a try without the display driver" "$(deep) $(level)" "refused s2idle"
rm -rf "$t/meta"/*; echo "sleep 60" > "$t/mem"; begin; ask; is "gone" "$(now) $(level)" "deep deep"; begin; is "after it" "$(deep) $(level) $(now) $(cat "$t/meta/own-sleep/lost" 2>/dev/null)" "failed s2idle  "; is "what was on" "$(grep -c "before it: genpd: ps_one stays on" "$t/log")" 1; off; is "light after it" "$(now)" light; on
# Without Touch ID the driver of the enclave is not there: the try asks for it, and so does a start with deep sleep
rm -rf "$t/meta"/* "$t/mod/apple_sep"; echo "echo 1 > $t/power/suspend_stats/success" > "$t/mem"; begin; is "nobody asked" "$(cat "$t/uevent" 2>/dev/null)" ""
( while [ ! -s "$t/uevent" ]; do sleep 0.1; done; mkdir "$t/mod/apple_sep" ) & ask; is "the enclave for a try" "$(deep) $(cat "$t/uevent" | sed 's/.* //')" "yes HACKBOOK=0"
rm -rf "$t/mod/apple_sep" "$t/uevent"; begin; is "the enclave at a start" "$(sed 's/.* //' "$t/uevent")" "HACKBOOK=0"; mkdir "$t/mod/apple_sep"
kill $p; wait $p 2>/dev/null; echo try > "$t/meta/own-sleep/deep"; p=; begin; sleep 0.5; is "no surprise after a start" "$(deep)" ""
[ $bad = 0 ] && echo PASS || { cat "$t/log"; exit 1; }
