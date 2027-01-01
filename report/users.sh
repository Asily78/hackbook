#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# About how many use Hackbook, without asking anybody's computer: My Mac looks for an update once a day, and GitHub counts how often
# that file was loaded, not by whom. sh users.sh FILE   (FILE keeps the earlier counts. Needs gh)
set -eu
keep=$1; touch "$keep"; now=$(date +%s)
all=$(gh api 'repos/Asily78/hackbook/releases?per_page=100' --jq '[.[].assets[]|select(.name=="update.txt").download_count]|add')
setup=$(gh api 'repos/Asily78/hackbook/releases?per_page=100' --jq '[.[].assets[]|select(.name=="Hackbook-Setup.zip").download_count]|add')
was=$(tail -1 "$keep"); echo "$now $all $setup" >> "$keep"
echo "Setup was loaded $setup times."
[ -n "$was" ] && set -- $was && [ $((now - $1)) -ge 43200 ] && echo "About $(( (all - $2) * 86400 / (now - $1) )) a day looked for an update since the last count." || echo "Count again after half a day or more to see how many use it a day."
