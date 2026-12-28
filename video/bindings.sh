#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Makes core/src/kernel.rs, the kernel's names and layouts in Rust. Only needed when the kernel's headers change. bindings.sh WORK
set -e; R=$(cd "$(dirname "$0")" && pwd); T=$1/t/bg; mkdir -p "$T/sys"
echo 'struct timeval { long tv_sec; long tv_usec; }; struct timespec { long tv_sec; long tv_nsec; };' > "$T/sys/time.h"
printf '#include <linux/videodev2.h>\n#include <linux/media.h>\n' > "$T/all.h"
bindgen "$T/all.h" --no-layout-tests --with-derive-default --use-core --no-doc-comments --raw-line '//! The kernel'"'"'s names and layouts for video, made by bindings.sh from linux/videodev2.h, v4l2-controls.h and media.h' \
	--allowlist-type 'v4l2_(ctrl_(h264|vp9|av1).*|capability|format|requestbuffers|buffer|plane|ext_controls?)|media_device_info' \
	--allowlist-var 'V4L2_(CID_STATELESS|H264|VP9|AV1|STATELESS|BUF_FLAG|CTRL_WHICH|PIX_FMT_).*' -- --target=aarch64-linux-gnu -nostdlibinc -I"$T" -I"$1/hdr/usr/include" > "$R/core/src/kernel.rs"
