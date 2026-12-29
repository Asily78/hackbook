#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# Fetches everything the build needs into work/, unpacks it and applies our patches. sources.sh [WORK]
# About 10 GB to download and 40 GB on the disk. The disk has to tell upper and lower case apart: the kernel has files that differ only in that.
# Nothing of this goes into the repository, and the image from Google must not be passed on.
set -e
R=${0:A:h}; W=${1:-$R/work}; mkdir -p $W/dl; W=${W:A}
LINUX=1ce5def3908e21552866975449f133e45f7e7183
AURA=c4de841f0bb7688824ddddbe892be85ed1edf91e
MESA=3cb8ea6edac27f4186c7712a664a46f03f701771
GBOS=3b08ed29a73858644c65f24e06ee2a7cfb7e3774
CF=16373615
CODEC2=e2f098935447ca4945946de5cb69db843fe3f003
BINDER=4f463a6b1de9198963dc6aff74154a504ba3f8f6
export PATH=/opt/homebrew/opt/erofs-utils/bin:/opt/homebrew/opt/e2fsprogs/sbin:/opt/homebrew/bin:$PATH
for n in dump.erofs fsck.erofs debugfs lz4; do whence $n > /dev/null || { print -u2 "$n is missing. See docs/building.md"; exit 1 }; done
touch $W/.a; [ ! -e $W/.A ] || { print -u2 "$W is on a disk that does not tell upper and lower case apart. See docs/building.md"; exit 1 }; rm $W/.a

# The sums of what is in the downloads. For archives they are over the files inside, see system/sum.py
typeset -A SUM
SUM=(
	linux 4d8bfce89ffd37db29790d7419df5d653e576146001f6d6c811ce9481b9b4fdb
	aura 95fabf4065df9bd3da522a1b07743df16efb50c9ffec2f89d820313113c3fad5
	mesa 1b12cecd741a4fca38fc8ca3d2c3c2312988dcc87f1a9ac36a91c12ab8fb282c
	quartz 6c98e76891e38ff6fe382d80148d28cb82b268ca3133ace3ff5553e405c954f1
	c2 cf1e8b451e8ed3d5675de633ab3d1b84abbe1ffc5c534015f87a7c1a5fbbe5cb
	ndk fc55d78dc8771f7b70d7e9e5a9e12b539dbe716654de8107c0cb0f51809dd9a7
	cros 80f7441b4f31c17b6b6b7f57f6c202944aad11d0ab23739a9ff88d8d34dec621
	cf 051caf8072ba9fb417e05999de2984752e44e13ce70b6c49c669f0a73db85c18
)
is() { python3 -I $R/system/sum.py $W/dl/$2 $SUM[$1] }	# NAME FILE
get() { [ -f $W/dl/$2 ] || { print "$2"; curl -fL -C - --retry 5 -H "Accept-Encoding: identity" -o $W/dl/$2.part $1; mv $W/dl/$2.part $W/dl/$2 } }
tree() {	# NAME COMMIT PATCH...
	local n=$1 c=$2; shift 2; [ ! -d $W/$n ] || return 0
	get https://codeload.github.com/aurora-silicon/${n:t}/tar.gz/$c ${n:t}-$c.tar.gz
	is ${n:t} ${n:t}-$c.tar.gz; rm -rf $W/$n.new; mkdir -p $W/$n.new; tar xzf $W/dl/${n:t}-$c.tar.gz -C $W/$n.new --strip-components 1
	for p in $@; do patch -d $W/$n.new -p1 -F0 -N -s < $p; done;	# Without any guessing: a patch that does not fit exactly stops here
	 mv $W/$n.new $W/$n
}
tree linux $LINUX $R/kernel/patches/*.patch
tree aura $AURA $R/loader/aura.patch
tree gpu/mesa $MESA $R/graphics/mesa.patch

if [ ! -d $W/gbos-vm ]; then git clone -q https://github.com/skylartaylor/gbos-vm.git $W/gbos-vm.new; git -C $W/gbos-vm.new checkout -q $GBOS; mv $W/gbos-vm.new $W/gbos-vm; fi

# Android's own virtual device: open parts that stand in for the chips of the Googlebook
if [ ! -d $W/aosp ]; then
	n=aosp_cf_arm64_only_phone-img-$CF.zip
	[ -f $W/dl/$n ] || get "$(python3 - https://ci.android.com/builds/submitted/$CF/aosp_cf_arm64_only_phone-userdebug/latest/$n <<'P'
import json, re, sys, urllib.request
print(json.loads(re.search(r"var JSVariables = (\{.*?\});", urllib.request.urlopen(sys.argv[1], timeout=60).read().decode()).group(1))["artifactUrl"])
P
)" $n
	is cf $n; python3 $W/gbos-vm/tools/unpack_cuttlefish.py $W/dl/$n $W/aosp
fi

# The image of the HP Googlebook 14, from Google
if [ ! -d $W/google ]; then
	get https://dl.google.com/device/recovery/quartz-user/17068098/recovery.zip quartz-recovery.zip
	is quartz quartz-recovery.zip; python3 -I $R/system/unpack.py google $W/dl/quartz-recovery.zip $W/img; mkdir -p $W/google.new
	for n in vendor system; do fsck.erofs --extract=$W/google.new/$n --no-preserve $W/img/$n.img > /dev/null & done; wait; mv $W/google.new $W/google
fi
[ -d $W/cf/apex ] || python3 -I $R/system/unpack.py apex $W/dl/aosp_cf_arm64_only_phone-img-$CF.zip $W/cf/apex $W/gbos-vm

# The headers of a C library that is close to Android's
if [ ! -d $W/gpu/musl ]; then
	z=$(brew --prefix zig)/lib/zig/libc/include; mkdir -p $W/gpu/musl.new; cp -R $z/generic-musl $z/aarch64-linux-musl $W/gpu/musl.new/; mv $W/gpu/musl.new $W/gpu/musl
fi
# Android's side of the video decoder
part() { [ -d $W/codec/src/$1 ] || { get https://android.googlesource.com/platform/frameworks/$2.tar.gz $1-$3.tar.gz; is $1 $1-$3.tar.gz; rm -rf $W/codec/src/$1.new; mkdir -p $W/codec/src/$1.new; tar xzf $W/dl/$1-$3.tar.gz -C $W/codec/src/$1.new; mv $W/codec/src/$1.new $W/codec/src/$1 } }
part c2 av/+archive/$CODEC2/media/codec2 $CODEC2
part ndk native/+archive/$BINDER/libs/binder/ndk $BINDER
(cd $R/speakers && cargo fetch -q); (cd $R/video/core && cargo fetch -q)
# The videos for the tests are in the package cros-codecs
[ -d $W/codec/src/cros-codecs-0.0.6 ] || { get https://static.crates.io/crates/cros-codecs/cros-codecs-0.0.6.crate cros-codecs-0.0.6.crate; is cros cros-codecs-0.0.6.crate; tar xzf $W/dl/cros-codecs-0.0.6.crate -C $W/codec/src }
print "Ready. docs/building.md has the next steps"
