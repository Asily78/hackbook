#!/bin/bash
# The kernel, its modules, the device tree and our own modules. kernel/build.sh
# defconfig also has the few drivers that only the tests use; system/order.py leaves them out of the parts for the Mac.
set -e
K=$(cd "$(dirname "$0")" && pwd); W=$K/../work; O=$W/out; J=-j$(sysctl -n hw.ncpu)
mkdir -p $O
if ! cmp -s $K/defconfig $O/.defconfig; then
	cp $K/defconfig $O/.config; bash $K/make.sh olddefconfig; cp $K/defconfig $O/.defconfig
fi
bash $K/make.sh Image modules dtbs $J
for m in $K/keylight $K/camera $K/monitors $K/../tests/padtest; do bash $K/make.sh M=$m modules; done
bash $K/make.sh INSTALL_HDR_PATH=$(cd $W && pwd -P)/hdr/usr headers_install
