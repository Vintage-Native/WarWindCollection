#!/usr/bin/env python3
"""Generate house_construction_refs.inc for level 64 category 1 requests."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (o[k] for k in ("loaded", "emit", "poke"))
tick = loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
off = 2 * 0x7628
t, u, h = 0x5044a0 + 124 * 60, 0x4ea7a0 + 120 * 33, 0x5044a0 + 124 * 138
ranges = [(0x587b0a + off, 8), (0x587b5f + off, 2), (0x587cf8 + off + 81, 81),
          (0x544124 + 257, 4), (0x544135 + 257, 1), (0x5441e1 + 257, 4),
          (t, 28), (t + 71, 4), (u, 4), (u + 12, 28), (u + 84, 5), (u + 97, 8),
          (h, 28), (h + 61, 2), (h + 79, 2), (0x4b3ae4, 4), (0x5425b8 + 9, 9 * 32)]
state = "".join(emit(p,n) for p,n in ranges)
for link in (u + 4, u + 8):
    state += f"cmpl $0,{link}; setne %al; movw $0xe9,%dx; out %al,%dx\n"
state += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
stride = sum(n for _,n in ranges) + 6
view = ""
for p,n in [(0x503f28, 1400), (0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)]:
    view += f"mov $-1,%eax; mov ${p},%esi; mov ${n},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
for build in (False, True):
    body, archive, level, _ = o["camera_setup"](64, (156,132), 1)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += "mov $6782,%eax\nadvance: push %eax\n" + tick + "pop %eax; dec %eax; jnz advance\n"
    body += poke(0x58806e + off, 2, 1) + poke(0x544124 + 257, 10000, 4)
    if build:
        body += poke(0x544135 + 257, 0, 1)
    intervals = [(20,1)] + ([(158,10),(20,1)] if build else [])
    for blocks, step in intervals:
        body += f"mov ${blocks},%eax; 7: push %eax; mov ${step},%eax; 8: push %eax\n"
        body += tick + state + "pop %eax; dec %eax; jnz 8b\n" + view + "pop %eax; dec %eax; jnz 7b\n"
    raw = o["present"](body, archive, level=level, timeout=1200)
    pos, timer = 0, 6782
    for blocks, step in intervals:
        for _ in range(blocks):
            timer += step
            data, slots, maps, frame = struct.unpack_from(f"<{stride*step}sIII", raw, pos)
            pos += len(data) + 12
            if timer == 6783:
                assert struct.unpack_from("<H", data, 8)[0] == (60 if build else 0)
            if build and timer == 6801:
                assert struct.unpack_from("<H", data, 134)[0] == 138
            if build and timer == 8393:
                assert struct.unpack_from("<H", data, 8)[0] == 0
            rng = struct.unpack_from("<I", data, len(data)-4)[0]
            print(f"    {{{timer}, 0x{zlib.crc32(data):08x}, 0x{slots:08x}, 0x{maps:08x}, 0x{rng:08x}, 0x{frame:08x}}},")
    assert pos == len(raw)
