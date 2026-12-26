#!/usr/bin/env python3
"""0x47917c, player 2, prepared category counts and cost boundaries."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
body, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
poke = overlay["poke"]
offset = 2 * 0x7628
for i in range(39):
    body += poke(0x587b54 + offset + 11 * i, 0, 2)
body += poke(0x5441a1 + 257, 9, 2)
for i in (9, 10):
    body += poke(0x5044a0 + 124 * i, 0, 1) + poke(0x5044a0 + 124 * i + 61, 10 if i == 9 else 0, 2)
body += poke(0x4b5e4c, 1, 1) + poke(0x4b5e5a, 600, 2)
for i in range(3):
    body += poke(0x4b7acc + 4 * i, 1, 4)
body += poke(0x4ea7a0 + 120 * 2 + 21, 0x6d, 1)
cases = [(2, 2, 1200, 0), (1, 1, 1200, 0), (1, 2, 1199, 0), (1, 2, 1200, 0),
         (1, 2, 1799, 24), (1, 2, 1800, 24), (1, 2, 599, 24)]
for mode, limit, funds, worker in cases:
    body += poke(0x587b09 + offset, mode, 1) + poke(0x58806e + offset, limit, 1)
    body += poke(0x544124 + 257, funds, 4) + poke(0x587b54 + offset, worker, 2)
    body += "mov $2,%eax; mov $0x47917c,%esi; call *%esi; push %eax; mov %esp,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb; pop %eax\n"
raw = overlay["present"](body, archive, level=level)
for case, (result,) in zip(cases, struct.iter_unpack("<I", raw), strict=True):
    print("    {" + ", ".join(map(str, (*case, result))) + "},")
