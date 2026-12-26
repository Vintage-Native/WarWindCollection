#!/usr/bin/env python3
"""Emit bridge_obstacle_refs.inc from the worker path at 0x4248e4."""
from pathlib import Path
import runpy
import struct

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, emit = o["poke"], o["emit"]
cell, base = 0x4f1f28 + 384 * 80 + 160, 0x5044a0
# Point the chosen corner at one chain. Relative positions distinguish
# an interior cell, a doorway, a solid wall and an out-of-bounds vehicle.
# (head, kind, subtype, state, flags, dx, dy, next)
cases = [
    (0, 0, 0, 0, 0, 0, 0, 0),
    (1, 2, 0, 0, 0, 0, 0, 0),
    (1, 2, 0, 0, 0, 0, 0, 3),
    (2, 2, 0, 0, 0, 0, 0, 0),
    (2, 2, 0, 2, 0, 0, 0, 0),
    (2, 2, 0, 3, 0, 0, 0, 0),
    (2, 2, 0, 1, 2, 0, 0, 0),
    (2, 2, 0, 1, 2, 0, 0, 3),
    (2, 3, 0, 0, 0, -1, -1, 0),
    (2, 3, 0, 0, 0, -2, -1, 0),
    (2, 4, 0, 0, 0, 0, 0, 0),
    (2, 5, 0, 0, 0, 0, 0, 0),
    (2, 8, 0, 0, 0, 0, 0, 3),
    (2, 1, 0, 0, 0, 0, 0, 0),
    (2, 1, 0, 0, 0, -1, -1, 0),
    (2, 1, 0, 0, 0, -2, -3, 0),
    (2, 1, 24, 0, 0, -2, -3, 0),
]
for case in cases:
    head, kind, sub, state, flags, dx, dy, link = case
    body = ""
    for y in range(-1, 3):
        for x in range(-1, 3):
            body += poke(cell + 384*y + 2*x, 0x0800, 2)
    # Controlled 4x4 house with a door on the bottom row. Thing 3
    # terminates the optional second link with a bridge.
    body += poke(0x4b5e4c + 3, 2 | (3 << 16), 4) + poke(0x4b5e4c + 7, 0x0404, 2)
    body += poke(base + 3*124 + 1, 4, 1) + poke(base + 3*124 + 14, 0, 2)
    t = base + 124 * (head or 2)
    body += poke(t, sub | kind << 8 | 2 << 16, 4) + poke(t+14, link, 2)
    body += poke(t+16, flags, 4) + poke(0x4ea7a0 + 240 + 21, state, 1)
    for corner in range(4):
        body += poke(t+4, (80 + corner%2 + dx) | ((80 + corner//2 + dy) << 16), 4)
        for mask in range(16):
            for i in range(4):
                ground = 0xf000 if mask & (1 << i) else 0x0800
                body += poke(cell + 384*(i//2) + 2*(i%2), ground | (head if i == corner else 0), 2)
            body += ("mov $1,%eax; mov $80,%edx; mov $80,%ebx; mov $0x4248e4,%esi; "
                     "call *%esi; mov %eax,0x388600;\n") + emit(0x388600, 4)
    raw = o["loaded"]["original"](0, scenario=o["scenario"], ground_click=False, after_click=body)
    values = struct.unpack_from("<64I", raw)
    assert set(values) <= {0, 1}
    masks = [sum(v << i for i, v in enumerate(values[j:j+16])) for j in range(0, 64, 16)]
    print("    {" + ", ".join(map(str, case)) + ", {" + ", ".join(f"0x{v:04x}" for v in masks) + "}},")
