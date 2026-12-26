#!/usr/bin/env python3
"""Generate menu_group_refs.inc from the level 22 construction menu."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded = overlay["loaded"]
poke, emit = overlay["poke"], overlay["emit"]
mouse, tick = loaded["click_message"], loaded["timer_tick"]()
body, archive, level, _ = overlay["camera_setup"](22, (228, 300))
point = 228 | (300 << 16)
body += tick*2 + mouse(0x201, 1, point) + mouse(0x202, 0, point)
# Wrap 0x41f261 to capture the return from 0x47b280 (EAX virtual key, plain RET).
body += poke(0x41f262, 0x386900-0x41f266, 4) + poke(0x388fc0, 0x47b280, 4)
stub = overlay["probe"].assemble("call *0x388fc0; mov %eax,0x388fc4; ret")
body += loaded["startup"]["poke_bytes"](0x386900, stub)
keys = [(ord("B"), 0), (8, 0), (49, 1)]
keys += [(key, mod) for mod in (0, 2) for key in range(48, 58)]
keys += [(ord("I"), 0)]
ranges = [(0x4b6168, 12), (0x4b60ec, 36), (0x4b6156, 2), (0x4b2640, 2),
          (0x4b274c, 2), (0x5440e2, 4), (0x4b99e0, 360), (0x4b2748, 4)]
observe = "".join(emit(a, n) for a, n in ranges)
for key, mod in keys:
    body += poke(0x388fc4, -1, 4)
    body += poke(0x388600, 0x8000 if mod == 1 else 0, 4)
    body += poke(0x388604, 0x8000 if mod == 2 else 0, 4)
    body += mouse(0x100, key, 1) + emit(0x388fc4, 4) + observe
    body += poke(0x388600, 0, 4) + poke(0x388604, 0, 4)
    body += tick + emit(loaded["PRESENTED_PIXELS"], 640*480)
raw = overlay["present"](body, archive, level=level, control=True)
records = struct.iter_unpack(f"<I{sum(n for _, n in ranges)}s307200s", raw)
for (key, mod), (handled, state, pixels) in zip(keys, records, strict=True):
    assert handled == (key in (ord("B"), ord("I")))
    if not handled:
        assert struct.unpack_from("<H", state)[0] and struct.unpack_from("<H", state, 50)[0] == 3
        if key == 8:
            opened = state
        assert state == opened
    print(f"    {{{key}, {mod}, {handled}, 0x{zlib.crc32(state):08x}, 0x{zlib.crc32(pixels):08x}}},")
