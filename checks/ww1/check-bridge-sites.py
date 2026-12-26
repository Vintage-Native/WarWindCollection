#!/usr/bin/env python3
"""Emit bridge_site_refs.inc for the AX=0 preview at 0x4248e4."""
from pathlib import Path
import runpy
import struct

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, emit = o["poke"], o["emit"]
cell, thing = 0x4f1f28 + 384 * 80 + 160, 0x5044a0 + 124 * 1
for dx, dy in [(4, 4), (0, -2), (2, 0), (0, 2), (-2, 0), (0, 0), (1, -2)]:
    # Type 4 covers a 2x2 footprint. Test full edges, overlap and a partial edge.
    body = poke(thing + 1, 4, 1) + poke(thing + 4, (80 + dx) | ((80 + dy) << 16), 4)
    body += poke(thing + 16, 0, 1) + poke(thing + 14, 0, 2)
    for y in range(-1, 3):
        for x in range(-1, 3):
            inside = dx <= x < dx + 2 and dy <= y < dy + 2
            body += poke(cell + 384*y + 2*x, int(inside), 2)
    for mask in range(16):
        for i in range(4):
            x, y = i % 2, i // 2
            inside = dx <= x < dx + 2 and dy <= y < dy + 2
            ground = 0xf000 if mask & (1 << i) else 0x0800
            body += poke(cell + 384*y + 2*x, ground | int(inside), 2)
        body += "xor %eax,%eax; mov $80,%edx; mov $80,%ebx; mov $0x4248e4,%esi; call *%esi; mov %eax,0x388600;\n"
        body += emit(0x388600, 4)
    raw = o["loaded"]["original"](0, scenario=o["scenario"], ground_click=False, after_click=body)
    values = struct.unpack_from("<16I", raw)
    assert set(values) <= {0, 1}
    print(f"    {{{dx}, {dy}, 0x{sum(v << n for n,v in enumerate(values)):04x}}},")
