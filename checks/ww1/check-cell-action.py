#!/usr/bin/env python3
"""Level 64 worker 24, order 44 with coincident, distant and adjacent cells."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
body += loaded["timer_tick"]()
body += poke(0x5440e5, 76, 1) + poke(0x5440e4, 1, 1) + poke(0x4b266d, 1, 1)
for row in range(2, 6):
    body += poke(0x545190 + 12 * row + 4, 0, 4)
t, u = 0x5044a0 + 124 * 24, 0x4ea7a0 + 120 * 2
body += poke(u + 97, 44, 4) + poke(u + 21, 76, 1) + poke(u + 40, 76, 1)
cells = [83 + 7 * 192, 85 + 7 * 192, 84 + 8 * 192]
for cell in cells:
    body += poke(u + 101, cell, 4) + loaded["timer_tick"]()
    body += emit(t + 4, 6) + emit(t + 16, 8) + emit(t + 71, 4)
    body += emit(u + 20, 6) + emit(u + 35, 6) + emit(u + 97, 8)
    for link in (u + 4, u + 8):
        body += f"cmpl $0,{link}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
    body += emit(0x57a990, 0x4800) + emit(loaded["PRESENTED_PIXELS"], 307200)
raw = overlay["present"](body, archive, level=level)
for cell, (state, maps, pixels) in zip(cells, struct.iter_unpack("<40s18432s307200s", raw), strict=True):
    assert bool(state[6] & 2) == (cell != cells[-1])
    assert state[-2:] == (bytes(2) if cell == cells[-1] else b"\1\1")
    print(f"    {{{cell}, 0x{zlib.crc32(state):08x}, 0x{zlib.crc32(maps):08x}, 0x{zlib.crc32(pixels):08x}}},")
