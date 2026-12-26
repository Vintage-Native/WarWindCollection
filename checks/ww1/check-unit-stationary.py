#!/usr/bin/env python3
"""Level 1 stationary frame dispatch and the event 4 update in state 10."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke, probe = (overlay[k] for k in ("loaded", "emit", "poke", "probe"))
opening, archive, level, _ = overlay["camera_setup"](1, (156, 132), 0)
tick = loaded["timer_tick"]()
opening += loaded["call"](0x412ea8, 0x80010002, 0, 0, 0) + tick * 2

# Thing 4 stands at (27,58). The west and southwest cells have occupants.
t, u, cells = 0x5044a0 + 124 * 4, 0x4ea7a0 + 120 * 25, 0x4f1f28
regions = [(t, 40), (u, 4), (u + 12, 108), (0x4b3ae4, 4), (0x5425b8, 9 * 32),
           (0x57a990, 0x4800), (cells, 0x12000)]
crc, output = loaded["install_crc"]()


def checksum(blocks):
    code = "mov $-1,%eax\n"
    for address, length in blocks:
        code += f"mov ${address},%esi; mov ${length},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code + output


sample = checksum(regions)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
sample += checksum(((loaded["PRESENTED_PIXELS"], 307200),))
sample += emit(t + 8, 1) + emit(t + 20, 1) + emit(u + 21, 1) + emit(u + 36, 1)
row = struct.Struct("<3I4BH")
directions = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
cases = [(10, d, 1) for d in range(8)] + [(10, 6, 0), (10, 6, 2), (10, 5, 5)]
cases += [(s, 6, 0) for s in (5, 83, 86, 94, 96, 105, 106, 107, 108, 113)]
for state, direction, event in cases:
    body = opening + poke(u + 21, state, 1) + poke(u + 20, direction, 1)
    body += f"orb $16,{u+36}\n"
    if event == 1:
        body += f"orb $16,{t+20}\n"
    if event > 1:
        body += loaded["call"](0x426ef8, 4, event, 4, 0)
    dx, dy = directions[direction]
    cell = cells + 2 * (192 * (58 + dy) + 27 + dx)
    body += "mov $10,%eax; 7: push %eax\n" + tick + sample + emit(cell, 2) + "pop %eax; dec %eax; jnz 7b\n"
    data = overlay["present"](body, archive, level=level)
    assert len(data) == row.size * 10
    print(f"    {{{state}, {direction}, {event}, {{")
    frames = list(row.iter_unpack(data))
    if state == 10:
        assert frames[0][5] == 10
        if event:
            assert frames[-1][5] == 0 and not (frames[-1][4] & 16 or frames[-1][6] & 16)
            assert frames[-1][-1] == frames[0][-1] & 0x7ff
        else:
            assert frames[-1][5] == 10 and frames[-1][-1] == frames[0][-1]
    for ram, rng, pixels, phase, flags, action, unit_flags, value in frames:
        print(f"        {{0x{ram:08x}, 0x{rng:08x}, 0x{pixels:08x}, {phase}, {flags}, {action}, {unit_flags}, {value}}},")
    print("    }},", flush=True)
