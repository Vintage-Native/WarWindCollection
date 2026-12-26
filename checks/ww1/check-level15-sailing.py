#!/usr/bin/env python3
"""Emit level15_sailing.inc for immediate placement and a delayed launch."""
from pathlib import Path
import runpy
import struct
import zlib

opening = runpy.run_path(str(Path(__file__).with_name("level15-opening.py")))
setup, archive, level, overlay, events, tick, click, mouse = (opening[k] for k in
    ("body", "archive", "level", "overlay", "events", "tick", "click", "mouse"))
emit = overlay["emit"]


def repeat(count, code):
    if not count:
        return ""
    return f"mov ${count},%eax;8:push %eax\n" + code + "pop %eax;dec %eax;jnz 8b\n"


at = 0
for end in sorted(events):
    setup += repeat(end-at-1, tick) + events[end] + tick
    at = end
setup += repeat(5211-at, tick)
pan = 569 | (173 << 16)
site = 276 | (252 << 16)
for delay, vehicle, paid in [(0, 308, 5331), (100, 311, 5436)]:
    t, u = 0x5044a0 + 124*304, 0x4ea7a0 + 120*16
    v, c = 0x5044a0 + 124*vehicle, 0x4e9828
    ranges = [(0x4b2640, 2), (0x4b60ec, 4), (0x544124, 4), (0x5440e4, 2),
              (t, 41), (u, 4), (u+12, 28), (u+84, 28), (v, 41), (c, 4), (c+12, 28),
              (0x544072, 2), (0x54413c, 1), (0x4b274c, 2), (0x4b264c, 1),
              (0x4c2db0, 16), (0x5424b8, 4), (0x4b33b8, 4)]
    ranges.extend((0x4f1f28 + 2*(192*y + 78), 12) for y in range(70, 77))
    # Two bytes span columns 72..87 on the sailing route.
    ranges.extend((base + y*24 + 9, 2) for base in (0x57a990, 0x57bb90, 0x57cd90, 0x57df90)
                  for y in range(69, 78))
    sample = "".join(emit(a, n) for a, n in ranges)
    frame = emit(overlay["loaded"]["PRESENTED_PIXELS"], 307200)
    inputs = {5212+delay: mouse(0x200, 0, pan) + mouse(0x204, 2, pan) + mouse(0x205, 0, pan),
              5213+delay: mouse(0x200, 0, site),
              5216+delay: mouse(0x201, 1, site) + mouse(0x202, 0, site)}
    frames = {5212, 5215+delay, 5217+delay, paid-1, paid, paid+1, 5452, 5573} | inputs.keys()
    if delay:
        inputs.update({6313: click(288, 264), 6314: click(288, 264), 6315: click(324, 156)})
        frames.update([5311, 5915, 5916, 5920, 6311, *range(6312, 6326), 6330, 6350])
    else:
        frames.update([5811, 5812, 5816, 6072, 6074, 6075, 6076, 6142, 6150])
    at = 5211
    body = setup
    for end in sorted(frames):
        body += repeat(end-at-1, tick + sample) + inputs.get(end, "") + tick + sample + frame
        at = end
    data = memoryview(overlay["present"](body, archive, level=level, timeout=480))
    size = sum(n for _, n in ranges)
    print("    {")
    for timer in range(5212, at+1):
        state, data = data[:size], data[size:]
        pixels = 0
        if timer in frames:
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        if timer == 5216 + delay:
            assert state[66] == 71
            assert struct.unpack_from("<HH", state, 85) == (79, 76)
        if timer == paid:
            assert struct.unpack_from("<I", state, 6)[0] == 536
            assert state[113:115] == bytes((1, 3))
        if timer >= paid:
            assert struct.unpack_from("<I", state, 178)[0] == 0
        if delay and timer >= 6312:
            assert state[167] == 200
            if timer >= 6313:
                assert state[137] == 1 and struct.unpack_from("<H", state, 158)[0] == 304
            if timer >= 6315:
                assert struct.unpack_from("<HH", state, 174) == (81, 70)
            if timer >= 6321:
                assert struct.unpack_from("<HH", state, 117) == (81, 70)
        if not delay and timer == 6075:
            assert state[167] == 132 and state[66] == 1 and struct.unpack_from("<H", state, 55)[0] == 337
        print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    print("    },")
    assert not data
