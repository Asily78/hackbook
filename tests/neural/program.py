"""The four tables that the firmware of the Neural Engine wants with a compiled program.
The layout follows libane of omarchy-ane (MIT, Copyright 2026 Joshua Warren)."""
import struct, sys
from pathlib import Path

INPUT, OUTPUT, SCRATCH, KERNEL = 1, 2, 3, 1007

def text(b, a, n):
    return b[a:a + n].split(b"\0")[0].decode()

def read(b):
    """Surfaces [(address, size, direction)], stream, kernel, scratch and the bases that the program starts with"""
    magic, _, chip = struct.unpack_from("<3I", b)
    if magic != 0xBEEFFACE or chip != 9:
        raise ValueError("not a program for the Neural Engine of the M5")
    surfaces, stream, kernel, scratch, bases, at = [], None, None, None, None, 32
    for _ in range(struct.unpack_from("<I", b, 16)[0]):
        kind, size = struct.unpack_from("<2I", b, at)
        if size < 8 or at + size > len(b):
            raise ValueError("damaged program")
        if kind == 0x19:
            name, (room,) = text(b, at + 8, 16), struct.unpack_from("<Q", b, at + 32)
            use, count = struct.unpack_from("<2I", b, at + 60)
            for k in range(count):
                s = at + 72 + 80 * k
                part, (address, length), (offset,) = text(b, s, 16), struct.unpack_from("<2Q", b, s + 32), struct.unpack_from("<I", b, s + 48)
                if name == "__FVMLIB":
                    if use not in (INPUT, OUTPUT):
                        raise ValueError("a surface that is neither input nor output")
                    surfaces.append((address, room, use))
                elif (name, part) == ("__TEXT", "__text"):
                    stream = b[offset:offset + length]
                elif part == "__kern_0" or (name, part) == ("__TEXT", "__const"):
                    kernel = address if part == "__kern_0" or kernel is None else kernel
                elif (name, part) == ("__DATA", "__bss"):
                    scratch = (address, length)
        elif kind == 4 and struct.unpack_from("<I", b, at + 8)[0] == 4:
            bases = at
        at += size
    if not stream or not surfaces or bases is None:
        raise ValueError("a part of the program is missing")
    return surfaces, stream, kernel, scratch, lambda slot: struct.unpack_from("<Q", b, bases + 16 * (slot + 1))[0]

def tasks(stream):
    """How many tasks, and which bases they use"""
    if struct.unpack_from("<I", stream)[0] not in (0, 1) or any(stream[4:16]):
        raise ValueError("unknown start of the stream")
    at, count, slots = 16, 0, set()
    while at < len(stream):
        words = struct.unpack_from("<I", stream, at)[0] >> 16 & 0x7FF
        if not words:
            if any(stream[at:at + 16]):
                raise ValueError("unknown words in the stream")
            at += 16
            continue
        end = at + 4 * words
        if end > len(stream):
            raise ValueError("a task that does not end")
        p = at + 4 * (10 if struct.unpack_from("<I", stream, at + 32)[0] & 3 == 3 else 9)
        while p < end:
            h = struct.unpack_from("<I", stream, p)[0]
            if h >> 31:
                n = 1 + bin(h >> 15 & 0xFFFF).count("1")
            else:
                n = (h >> 15 & 0x3F) + 1
                if h >> 29 & 1:
                    slots.add(h >> 23 & 0x3F)
            p += 4 + 4 * n
        if p != end:
            raise ValueError("a task with a wrong length")
        count, at = count + 1, end + 15 & ~15
    return count, sorted(slots)

def make(b):
    surfaces, stream, kernel, scratch, base = read(b)
    count, slots = tasks(stream)
    ids, free = {}, iter(range(5, 0x3D))
    outputs = [s for s in surfaces if s[2] == OUTPUT]
    if not outputs:
        raise ValueError("no output")
    ids[outputs[0][0]] = 4
    for s in [s for s in surfaces if s[2] == INPUT] + outputs[1:]:
        ids[s[0]] = next(free)
    if scratch:
        surfaces = surfaces + [(*scratch, INPUT)]
        ids[scratch[0]] = next(free)
    generic = bytearray(0x208 + 0x30 * len(surfaces))
    struct.pack_into("<2I", generic, 0, 1, 16)
    struct.pack_into("<I", generic, 0x204, len(surfaces))
    for k, (address, size, use) in enumerate(surfaces):
        struct.pack_into("<3I4xI12xQI", generic, 0x208 + 0x30 * k, 1, ids[address], use - 1, use, size, 0xFFFF)
    links = []
    for slot in slots:
        a = base(slot)
        if a:
            if a not in ids and a != kernel:
                raise ValueError(f"base {slot} leads nowhere")
            links.append((slot, ids.get(a, KERNEL)))
    if not 0 < len(links) <= 128:
        raise ValueError("wrong number of bases")
    operation = bytearray(0x410)
    struct.pack_into("<I8xI", operation, 0, 1, len(links))
    for k, link in enumerate(links):
        struct.pack_into("<2I", operation, 16 + 8 * k, *link)
    return {"generic.bin": bytes(generic), "operation.bin": bytes(operation),
            "procedure.bin": struct.pack("<2I2Q8I", 1, 0, 0x18, 0x20, 1, 3, 0, 0, 1, 0, 0xFFFFFFFF, 4),
            "properties.bin": struct.pack("<4I3Q", 1, 0, 0, count, 0, 0, len(stream))}
