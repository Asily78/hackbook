# SPDX-License-Identifier: GPL-3.0-or-later
"""Google's Wi-Fi library asks a Qualcomm radio what it can do at the same time and passes on an empty answer of any
other radio as if it were one. Say "not supported" instead, so that the service uses its own list."""
import struct, sys
from pathlib import Path
def fixed(b):
    b = bytearray(b); at = 0x91178	# wifi_get_supported_iface_concurrency_matrix: a branch to the real one
    w, = struct.unpack_from("<I", b, at); assert w >> 26 == 5, hex(w)
    off = (w & 0x3ffffff) - ((w & 0x2000000) << 1); to = at + off * 4
    struct.pack_into("<II", b, to, 0x12800040, 0xd65f03c0)	# return -3
    return bytes(b)
