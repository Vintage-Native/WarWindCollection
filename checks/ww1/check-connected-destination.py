#!/usr/bin/env python3
"""0x4818ac on prepared level 64 cells. Bit i marks disconnected step i+1."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
poke = overlay["poke"]
cases = []
for dx, dy, blocked in [(1, 0, 1), (5, 0, 31), (5, 0, 17), (5, 0, 28),
                        (-6, 2, 40), (2, -6, 48), (-4, -4, 10), (4, 4, 12),
                        (0, 5, 16), (0, -5, 24), (6, 2, 0)]:
    start = 78 | (94 << 16)
    goal = (78 + dx) | ((94 + dy) << 16)
    cases.append((start, goal, blocked))
    for i in range(max(abs(dx), abs(dy)) + 1):
        x = 78 + max(-i, min(i, dx))
        y = 94 + max(-i, min(i, dy))
        cell = x + 192 * y
        gap = bool((blocked << 1) & (1 << i))
        body += poke(0x605dd0 + cell, 2 if gap else 1, 1)
        body += poke(0x5e1dd0 + 4 * cell, int(gap), 4)
    body += f"push ${goal}; mov %esp,%edx; mov ${start},%eax; mov $0x4818ac,%esi; call *%esi\n"
    body += "mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
raw = overlay["present"](body, archive, level=level)
for case, (result,) in zip(cases, struct.iter_unpack("<I", raw), strict=True):
    print("    {" + ", ".join(f"0x{x:08x}" for x in (*case, result)) + "},")
