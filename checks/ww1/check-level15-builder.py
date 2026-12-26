#!/usr/bin/env python3
"""Emit level15_builder.inc for an unmodified Level 15 B, T placement."""
from pathlib import Path
import runpy
import struct
import zlib

h = runpy.run_path(str(Path(__file__).with_name("check-heal-command.py")))
overlay, tick, click, mouse = (h[k] for k in ("overlay", "tick", "click", "mouse"))
body, archive, level, _ = overlay["camera_setup"](15, (156, 132), 2)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
ranges = [(0x4b2640, 2), (0x4b60ec, 16), (0x544124, 24)]
for actor, slot in [(304, 16), (262, 1), (263, 4), (295, 2), (300, 3), (302, 5), (303, 6), (314, 19)]:
    t, u = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
    ranges.extend([(t, 45), (u, 4), (u+12, 28)])
ranges.extend([(0x5044a0 + 124*314 + 59, 8), (0x54417a, 1), (0x54418e, 4),
               (0x5441e5, 2), (0x5441a5, 44), (0x5441a5 + 9*257, 44)])
sample = "".join(overlay["emit"](a, n) for a, n in ranges)
sample += overlay["emit"](0x5e0ae0, 16)
frame = overlay["emit"](overlay["loaded"]["PRESENTED_PIXELS"], 307200)
site = 228 | (156 << 16)
events = {1849: mouse(0x100, ord("B"), 1), 1850: mouse(0x100, ord("G"), 1),
          3: click(300, 276), 4: mouse(0x100, ord("B"), 1), 5: mouse(0x100, ord("T"), 1),
          6: mouse(0x200, 0, site), 8: mouse(0x201, 1, site) + mouse(0x202, 0, site)}
frames = {1, 2, 3, 4, 5, 6, 7, 8, 27, 30, 31, 32, 33, 34, 50, 75, 98, 99, 100,
          125, 152, 400, 751, 752, 753, 1000, 1500, 1847, 1848, 1849, 1850}
at = 0
for end in sorted(frames):
    if end > at + 1:
        body += f"mov ${end-at-1},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
    body += events.get(end, "") + tick + sample + frame
    at = end
data = memoryview(overlay["present"](body, archive, level=level, timeout=360))
size = sum(n for _, n in ranges)
for timer in range(1, at + 1):
    state, data = data[:size], data[size:]
    slots = bytes(bool(v) for v in struct.unpack_from("<4I", data))
    data = data[16:]
    assert slots[:2] == bytes((timer < 33, timer < 32))
    pixels = 0
    if timer in frames:
        pixels, data = zlib.crc32(data[:307200]), data[307200:]
    assert struct.unpack_from("<I", state, 18)[0] == (2250 if timer < 31 else 750)
    assert state[38] == (timer >= 752)
    assert state[42 + 7*77 + 24] == (10 if timer < 99 else 1)
    if timer >= 1849:
        assert struct.unpack_from("<HH", state, 2) == (0, 2)
    if timer in (31, 32):
        for index in range(1, 7):
            flags = struct.unpack_from("<I", state, 42 + index*77 + 72)[0]
            assert flags == ((0x100 if timer == 31 else 0x2400) | (12 if index == 1 else 0))
    print(f"    {{0x{zlib.crc32(slots, zlib.crc32(state)):08x}, 0x{pixels:08x}}},")
assert not data
