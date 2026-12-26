#!/usr/bin/env python3
"""Level 64 from spawn. Generate level64_travel.inc."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

parser = argparse.ArgumentParser()
parser.add_argument("--waypoint", action="store_true", help="generate level64_reveal.inc")
waypoint = parser.parse_args().waypoint

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
tick = loaded["timer_tick"]()
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n" + tick
actor, neutral = (0x5044a0 + 124 * i for i in (75, 253))
ranges = [(actor, 4), (actor+16, 10), (0x4ea7a0+120*48+12, 108), (0x4b33ac, 12),
          (actor+4, 6), (neutral+4, 6), (0x5425a8, 4), (0x5044a0+124*192+8, 1),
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
def timers(count):
    return f"mov ${count},%eax; 8:push %eax\n" + tick + sample + "pop %eax; dec %eax; jnz 8b\n"


def click(x, y, right=False):
    pos = x | (y << 16)
    down = 0x204 if right else 0x201
    return mouse(0x200, 0, pos) + mouse(down, 2 if right else 1, pos) + mouse(down+1, 0, pos)


body += click(204, 204) + tick + sample
if waypoint:
    body += click(561, 185) + timers(325)
body += click(576, 190) + tick + sample
body += (click(576, 190, True) if waypoint else click(562, 185, True))
body += timers(270 if waypoint else 355)
raw = overlay["present"](body, archive, level=level)
row = struct.Struct(f"<{sum(n for _, n in ranges)}sIII")
assert len(raw) == (599 if waypoint else 359) * row.size
for timer, (state, rng, minimap, frame) in enumerate(row.iter_unpack(raw), 2):
    if waypoint:
        if timer in (500, 501, 511, 512):
            bank, *counts = struct.unpack_from("<III", state, 122)
            hits = [struct.unpack_from("<H", state, len(state)-5120+2560*bank+10*i)[0]
                    for i in range(counts[bank])]
            visible = [i for i in hits if 253 <= i <= 258 or i == 266]
            assert visible == ([] if timer == 500 else [266, *range(253, 256 if timer < 512 else 259)])
        if timer == 551:
            assert struct.unpack_from("<HH", state, 134) == (92, 108)
    elif timer in (318, 319):
        assert struct.unpack_from("<H", state, 18)[0] == (55 if timer == 318 else 0)
    elif timer == 343:
        assert state[:4] == bytes(4)
    print(f"    {{{timer}, 0x{zlib.crc32(state):08x}, 0x{minimap:08x}, 0x{rng:08x}, 0x{frame:08x}}},")
