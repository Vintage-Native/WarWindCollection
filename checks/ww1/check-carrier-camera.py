#!/usr/bin/env python3
"""Generate carrier_camera_refs.inc for level 1 control-group recalls."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, emit, loaded = o["poke"], o["emit"], o["loaded"]
archive = o["probe"].app / "Data" / "RES.000"
body = o["campaign"]["opening_layers"](0, archive.read_bytes(), o["menu"]) + o["menu"]["bind_archive_module"](2, 0)
body += poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1) + o["menu"]["pointer"](0x200, (260, 252))
tick = loaded["timer_tick"]()
body += tick*2 + poke(0x4b99e0 + 36, 1, 4) + "orb $32,0x50452e\n"
# Prepare a local vehicle list independently of the world drawing list.
for i, (x, y) in enumerate([(31, 63), (20, 51)]):
    t = 0x5044a0 + 124*(1900+i)
    body += poke(t+1, 3, 1) + poke(t+2, 90+i, 2) + poke(t+4, x | y << 16, 4)
    body += poke(t+61, 0 if i else 1901, 2)
seats = 0x4e980c + 40*90
cases = [(0, 0), (0, 1), (1, 2), (1, 3), (2, 0), (3, 0)]
for car, seat in cases:
    body += poke(0x54419d, 0 if car == 3 else 1900, 2)
    for offset in (0, 4, 40, 44):
        body += poke(seats+offset, 0, 4)
    if car < 2:
        body += poke(seats+40*car+2*seat, 1, 2)
    body += loaded["click_message"](0x100, ord("1"), 1)
    body += emit(0x4b342c, 1) + emit(0x4b2640, 2) + emit(0x4b274c, 2) + emit(0x5440e2, 4)
    body += tick + emit(loaded["PRESENTED_PIXELS"], 640*480)
records = struct.iter_unpack("<BHHI307200s", o["present"](body, archive))
for (car, seat), (owner, head, focus, camera, pixels) in zip(cases, records, strict=True):
    assert (owner, head, focus) == (1, 1, 1)
    assert camera == (0x14350a1a, 0x09290414, 0x0d2f0617, 0x0d2f0617)[car]
    print(f"    {{{car}, {seat}, 0x{camera:08x}, 0x{zlib.crc32(pixels):08x}}},")
