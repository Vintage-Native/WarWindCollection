#!/usr/bin/env python3
"""Trace the original Level 15 economy and G from a fresh campaign start."""
from pathlib import Path
import runpy
import struct
import zlib

opening = runpy.run_path(str(Path(__file__).with_name("level15-opening.py")))
body, archive, level, overlay, events, tick = (opening[k] for k in
    ("body", "archive", "level", "overlay", "events", "tick"))

ranges = [(0x4b2640, 2), (0x4b60ec, 16), (0x544124, 24)]
for actor, slot in [(326, 22), (327, 23), (271, 8), (272, 9), (304, 16), (314, 19)]:
    t, u = 0x5044a0 + 124*actor, 0x4ea7a0 + 120*slot
    ranges.extend([(t, 41), (u, 4), (u+12, 28), (u+84, 28)])
# On timer 3960 unit 327 drops item 302 at (79,82).
ranges.extend([(0x5044a0 + 124*302, 27), (0x4f1f28 + 2*(82*192 + 79), 2)])
sample = "".join(overlay["emit"](a, n) for a, n in ranges)
frame = overlay["emit"](overlay["loaded"]["PRESENTED_PIXELS"], 307200)
frames = {1, 30, 31, 32, 99, 991, 992, 993, 1000, 1012, 1248, 1434, 1450, 1476,
          1622, 2074, 2508, 3104, 3133, 3856, 3959, 3960, 3971, 3983, 4632, 4952, 5040, 5211} | events.keys()
at = 0
for end in sorted(frames):
    if end > at + 1:
        body += f"mov ${end-at-1},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
    body += events.get(end, "") + tick + sample + frame
    at = end
data = memoryview(overlay["present"](body, archive, level=level, timeout=480))
size = sum(n for _, n in ranges)
for timer in range(1, at + 1):
    state, data = data[:size], data[size:]
    pixels = 0
    if timer in frames:
        pixels, data = zlib.crc32(data[:307200]), data[307200:]
    funds = struct.unpack_from("<I", state, 18)[0]
    assert state[34] == (timer >= 992) and state[38] == (timer >= 3856)
    if timer in (3959, 3960):
        item = state[-29:-2]
        assert item[:2] == bytes((3, 6)) and struct.unpack_from("<H", item, 25)[0] == 170
        assert struct.unpack_from("<HH", item, 4) == ((0, 0) if timer == 3959 else (79, 82))
        assert bool(item[16] & 32) == (timer == 3959)
    if timer >= 5209:
        assert funds == 1786
        assert struct.unpack_from("<HH", state, 2) == ((0, 2) if timer == 5209 else (71, 8))
    print(f"    {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
assert not data
