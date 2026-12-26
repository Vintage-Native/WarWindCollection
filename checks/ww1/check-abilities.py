#!/usr/bin/env python3
"""Compare 0x455674 on a prepared actor in level 64 across all four races."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
poke = overlay["poke"]
player = 0x5440f8
actor = 0x5044a0 + 124 * 24
unit = 0x4ea7a0 + 120 * 2
cases = []
for race in range(4):
    for category, flags, enabled, extra, rank, research in [
        (9, 0, 1, 1, 255, 0xffffffff),
        (10, 0, 1, 1, 255, 0xffffffff),
        (10, 5, 1, 1, 255, 0xffffffff),
        (10, 0, 1, 0, 255, 0xffffffff),
        (10, 0, 1, 1, 0, 0xffffffff),
        (10, 0, 1, 1, 255, 0),
        (10, 0, 0, 1, 255, 0xffffffff),
        (11, 0, 1, 1, 255, 0xffffffff),
    ]:
        sub = 12 + 10 * race + category - 1
        cases.append((race, sub, category, flags, enabled, extra, rank, research))
        body += poke(actor, sub, 1) + poke(unit + 39, flags, 1)
        body += poke(0x4b3c38 + 32 * sub, category, 1)
        body += poke(0x4b3c4a + 32 * sub, rank, 1)
        body += poke(player + 42, race, 1) + poke(player + 65, enabled, 1)
        body += poke(player + 124, extra, 1) + poke(player + 144, research, 4)
        body += f"mov ${category},%eax; mov $24,%edx; mov ${player},%ebx; mov $0x455674,%esi; call *%esi\n"
        body += "push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
raw = overlay["present"](body, archive, level=level)
for case, result in zip(cases, struct.iter_unpack("<I", raw), strict=True):
    print("    {" + ", ".join(map(str, case[:-1])) + f", 0x{case[-1]:08x}, 0x{result[0]:08x}}},")
