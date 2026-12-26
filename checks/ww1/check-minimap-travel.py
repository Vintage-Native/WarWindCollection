#!/usr/bin/env python3
"""Level 7 from spawn. Generate minimap_travel.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
body, archive, level, _ = overlay["camera_setup"](7, (156, 132), 0)
tick = loaded["timer_tick"]()
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n" + tick
actor, neutral = (0x5044a0 + 124 * i for i in (9, 212))
ranges = [(actor+4, 6), (neutral+4, 6), (0x5425a8, 4), (0x4ea7a0+120*20+84, 4),
          (0x5440e2, 4), (0x4b272a, 4), (0x4b33c8, 4), (0x4b264c, 1),
          (0x544124, 8), (0x4b2640, 2), (0x5424b8, 4), (0x4b33b8, 4),
          (0x545190, 0x480), (0x556410, 0x480), (0x4c2de8, 0x1400)]
sample = "".join(emit(addr, size) for addr, size in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
for address, size in [(loaded["MINIMAP"], 0x3000), (loaded["PRESENTED_PIXELS"], 307200)]:
    sample += f"mov $-1,%eax; mov ${address},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
mouse = loaded["click_message"]
body += (tick + sample) * 2
for x, y in [(276, 132), (591, 199)]:
    pos = x | (y << 16)
    body += mouse(0x200, 0, pos) + mouse(0x201, 1, pos) + mouse(0x202, 0, pos) + tick + sample
body += mouse(0x204, 2, pos) + mouse(0x205, 0, pos)
body += "mov $245,%eax; 8:push %eax\n" + tick + sample + "pop %eax; dec %eax; jnz 8b\n"
body += mouse(0x204, 2, pos) + tick + sample
for x, y in [(530, 136), (626, 232), (591, 199)]:
    pos = x | (y << 16)
    body += mouse(0x200, 2, pos) + tick + sample
body += mouse(0x205, 0, pos) + tick + sample
raw = overlay["present"](body, archive, level=level)
row = struct.Struct(f"<{sum(n for _, n in ranges)}sIII")
assert len(raw) == 254 * row.size
for timer, (state, rng, minimap, frame) in enumerate(row.iter_unpack(raw), 2):
    if timer in (230, 231):
        assert struct.unpack_from("<I", state, 12)[0] == timer - 228
    if timer in (122, 123):
        assert struct.unpack_from("<II", state, 33) == ((13000,) * 2 if timer == 122 else (73000,) * 2)
    if timer == 238:
        assert struct.unpack_from("<HH", state) == (122, 126)
    if timer >= 251:
        assert tuple(state[22:24]) == [(116,112), (0,0), (172,170), (116,112), (116,112)][timer-251]
    print(f"    {{{timer}, 0x{zlib.crc32(state):08x}, 0x{minimap:08x}, 0x{rng:08x}, 0x{frame:08x}}},")
