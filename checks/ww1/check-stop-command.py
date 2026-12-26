#!/usr/bin/env python3
"""Generate stop_command.inc for level 7 selection, movement, S and restart."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit = overlay["loaded"], overlay["emit"]
setup, archive, level, _ = overlay["camera_setup"](7, (156, 132), 0)
tick, mouse = loaded["timer_tick"](), loaded["click_message"]
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n" + tick
ranges = [(0x4b2640, 2), (0x4b60ec, 16), (0x4b6156, 2), (0x4b6168, 12), (0x4b264c, 1)]
for actor, slot in [(9, 20), (10, 21)]:
    t, u = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
    ranges.extend([(t, 49), (t+67, 8), (u, 4), (u+12, 108)])
sample = "".join(emit(a, n) for a, n in ranges)
for slot in (20, 21):
    for offset in (4, 8):
        sample += f"cmpl $0,{0x4ea7a0+120*slot+offset}; setne %al; mov $0xe9,%dx; out %al,%dx\n"
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for addr, size in [(0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)]:
    sample += f"mov $-1,%eax;mov ${addr},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for _, n in ranges)+4}sIII")


def click(x, y):
    point = x | (y << 16)
    return mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point)


for group in (0, 1):
    body = setup
    for timer in range(2, 26):
        if timer == 4 and group:
            start, end = 255 | (110 << 16), 340 | (143 << 16)
            body += mouse(0x200, 0, start) + mouse(0x201, 1, start)
            body += mouse(0x200, 1, end) + mouse(0x202, 0, end)
        elif timer == 4:
            body += click(276, 132)
        if timer in (5, 16):
            body += click(591, 199)
        if timer in (10, 21):
            body += mouse(0x100, ord("S"), 1) + sample
        body += tick + sample
    data = overlay["present"](body, archive, level=level)
    assert len(data) == row.size * 26
    for index, (state, rng, maps, pixels) in enumerate(row.iter_unpack(data)):
        if index in (8, 20):
            assert struct.unpack_from("<4H", state) == (9, 0, 1, 19)
            assert not any(state[-4:])
            assert all(not state[33+169*i+16] & 2 for i in range(group+1))
        print(f"    {{{group}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{maps:08x}, 0x{pixels:08x}}},")
