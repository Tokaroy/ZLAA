#!/usr/bin/env python3
"""las_save.py file [--pos x,y,z] [--level NAME] [--name NAME] [--start NAME] [--zone N]: edit a Link's Awakening (Switch) save file in place
and fix its two checksums. Layout (found 2026-11-29): header 0xE0 bytes (CRC at +4), body 0x5E00 bytes from 0xE0
(CRC at body +0x5DE4). CRC32 table, register starts at 0xEDB88320, no final xor, over the part with its CRC zeroed.
Body: level name at 0x54C0, start point at 0x5500 ("$NONE": the position), position x,y,z at 0x559C (floats).
Zone id (the room's, as in the level files; the file select shows its name from LocationName.gsheet) at
header 0xD0 and body 0x55AC (file offsets). A save with a wrong CRC loads as a new game."""
import argparse, struct, zlib

HEADER, BODY, BODY_CRC = 0xE0, 0x5E00, 0x5DE4

def crc(b):
    return zlib.crc32(b, 0xEDB88320 ^ 0xFFFFFFFF) ^ 0xFFFFFFFF

def fix(d):
    body = bytearray(d[HEADER:HEADER + BODY]); body[BODY_CRC:BODY_CRC + 4] = b"\0" * 4
    struct.pack_into("<I", d, HEADER + BODY_CRC, crc(bytes(body)))
    head = bytearray(d[:HEADER]); head[4:8] = b"\0" * 4
    struct.pack_into("<I", d, 4, crc(bytes(head)))

def put_str(d, off, size, s):
    b = s.encode()
    assert len(b) < size
    d[off:off + size] = b + b"\0" * (size - len(b))

if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("file"); a.add_argument("--pos"); a.add_argument("--level"); a.add_argument("--name"); a.add_argument("--start")
    a.add_argument("--zone", type=int)
    a.add_argument("--show", action="store_true")
    o = a.parse_args()
    d = bytearray(open(o.file, "rb").read())
    assert len(d) == HEADER + BODY and struct.unpack_from("<I", d, 0)[0] == 14, "not a save file"
    if o.pos:
        struct.pack_into("<3f", d, 0x559C, *map(float, o.pos.split(",")))
    if o.level:
        put_str(d, 0x54C0, 0x40, o.level); put_str(d, 0x38, 0x40, o.level)
    if o.start:
        put_str(d, 0x5500, 0x40, o.start)
    if o.zone is not None:
        struct.pack_into("<I", d, 0xD0, o.zone); struct.pack_into("<I", d, 0x55AC, o.zone)
    if o.name:
        n = o.name.encode("utf-16-le") + b"\0\0"; d[0x20:0x20 + len(n)] = n
    fix(d)
    open(o.file, "wb").write(d)
    print("level", d[0x54C0:0x5500].split(b"\0")[0].decode(), "start", d[0x5500:0x5540].split(b"\0")[0].decode(),
          "pos", struct.unpack_from("<3f", d, 0x559C), "zone", struct.unpack_from("<I", d, 0xD0)[0])
