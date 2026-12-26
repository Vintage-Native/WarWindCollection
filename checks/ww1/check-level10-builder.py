#!/usr/bin/env python3
"""Emit level10_builder.inc for Level 10 G rejection and C construction."""
from pathlib import Path
import runpy
import struct
import zlib

h = runpy.run_path(str(Path(__file__).with_name("check-heal-command.py")))
overlay, tick, click, mouse = (h[k] for k in ("overlay", "tick", "click", "mouse"))
body, archive, level, _ = overlay["camera_setup"](10, (156, 132), 1)
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
emit = overlay["emit"]
t, u = 0x5044a0 + 124*197, 0x4ea7a0 + 120*92
ranges = [(0x4b2640, 2), (0x4b60ec, 4), (0x4b6104, 4), (0x544124, 24),
          (u+12, 28), (t, 41), (0x5044a0 + 124*167, 41), (0x544188, 4),
          (0x544072, 2), (0x4c2db0, 16)]
ranges.extend((0x4f1f28 + 2*(192*y + 43), 8) for y in range(11, 17))
ai = 0x587b0a + 5*0x7628
ranges += [(ai, 8), (ai+74, 66), (0x544124 + 4*257, 24), (0x544188 + 4*257, 4)]
sample = "".join(emit(a, n) for a, n in ranges)
sample += "cmpl $0,0x5e0ae0;setne 0x388000\n" + emit(0x388000, 1)
frame = emit(overlay["loaded"]["PRESENTED_PIXELS"], 307200)
events = {3: click(420, 108), 7: mouse(0x200, 0, 444 | (348 << 16)), 9: click(444, 348)}
for timer, key in [(4, 'B'), (5, 'G'), (6, 'C'), (3050, 'B'), (3051, 'G')]:
    events[timer] = mouse(0x100, ord(key), 1)
frames = set(range(1, 12)) | {25, 50, 75, 89, 90, 91, 1052, 1053, 1054, 2000, *range(3047, 3053)}
at = 0
for end in sorted(frames):
    if end > at + 1:
        body += f"mov ${end-at-1},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
    body += events.get(end, "") + tick + sample + frame
    at = end
# Separate positive control after the uninterrupted replay. Skip the first
# candidate (168), match 4 and 3, then check which position was distributed.
members = (21, 20, 14, 15, 16, 22, 13, 17, 11, 12, 23, 18, 19)
for actor in (4, 3):
    body += f"orb $32,{0x5044a0 + 124*actor + 16}\n"
body += "mov $0x4601c8,%eax;call *%eax\n" + emit(0x5e0ae0, 4) + emit(0x5044a0 + 124*4 + 4, 4)
for actor in members:
    member = 0x5044a0 + 124*actor
    body += emit(member+16, 2) + emit(member+41, 4)
    body += f"mov {member+45},%eax;mov (%eax),%esi;mov $0x388000,%edi;movsl;mov 4(%eax),%esi;mov %esi,(%edi);mov 8(%eax),%esi;add $4,%edi;mov $3,%ecx;rep movsl\n"
    body += emit(0x388000, 20)
data = memoryview(overlay["present"](body, archive, level=level, timeout=480))
size = 1 + sum(n for _, n in ranges)
for timer in range(1, at + 1):
    state, data = data[:size], data[size:]
    pixels = 0
    if timer in frames:
        pixels, data = zlib.crc32(data[:307200]), data[307200:]
    assert struct.unpack_from("<I", state, 10)[0] == (3000 if timer < 90 else 500)
    assert state[26] == (timer >= 1053)
    assert state[43] == (11 if 9 <= timer < 3049 else 0)
    if timer in (5, 3051):
        assert struct.unpack_from("<HHH", state) == (197, 0, 2)
    print(f"    {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
assert len(data) == 8 + 26*len(members)
assert not any(data[:4])
for flags, action, pos, kind, value, tail, link in struct.iter_unpack("<H6I", data[8:]):
    assert flags & 0x800 and action == 2 and pos == int.from_bytes(data[4:8], "little")
    assert (kind, value, tail, link) == (4, 1, 0, 0)
print(f"    {{0x{zlib.crc32(data):08x}, 0}},")
