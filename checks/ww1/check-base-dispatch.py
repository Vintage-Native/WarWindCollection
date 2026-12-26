#!/usr/bin/env python3
"""Level 64 category 0 dispatch. Generate base_dispatch.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
setup, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
tick = loaded["timer_tick"]()
setup += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi; mov $797,%eax; 7:push %eax;\n"
setup += tick + "pop %eax; dec %eax; jnz 7b;\n"
setup += poke(0x5440e5, 94, 1) + poke(0x5440e4, 114, 1) + poke(0x4b266d, 1, 1)
for row in range(57, 68):
    setup += poke(0x545190 + 12*row + 4, 0, 4)
off = 2 * 0x7628
t, u = 0x5044a0 + 124*29, 0x4ea7a0 + 120*7
areas = 0x587ede + off
ranges = [(0x587b54+off, 2), (0x587cf8+off, 81), (areas, 401), (t, 49), (u, 4),
          (u+12, 108), (0x587b0a+off, 8), (0x587b54+off+11, 55), (0x544124+257, 24),
          (0x5441a1+257, 2), (0x503f28, 1400), (0x5425b8, 0x1a5e),
          (0x4f1f28 + 2*(192*117+94), 384*15)]
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb;\n"
crc, output = loaded["install_crc"]()
sample += f"mov $-1,%eax;mov ${loaded['PRESENTED_PIXELS']},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
record = struct.Struct(f"<{sum(n for _, n in ranges)}sII")
for case in (1, 2):
    body = setup + tick + sample + poke(0x5441a1+257, 0, 2) + poke(0x544134+257, 0, 1)
    if case == 2:
        # Last rectangle includes the center at its bottom right corner, count still zero.
        body += poke(areas + 19*20 + 4, 104, 2) + poke(areas + 19*20 + 6, 124, 2)
    body += "mov $100,%eax; 7:push %eax;\n" + tick + sample + "pop %eax; dec %eax; jnz 7b;\n"
    data = overlay["present"](body, archive, level=level)
    assert len(data) == 101 * record.size
    for timer, (state, rng, pixels) in enumerate(record.iter_unpack(data), 798):
        if timer == 799:
            assert struct.unpack_from("<HHII", state) == (29, 29, 102, 122)
            assert state[483] == 2 - case
            assert struct.unpack_from("<5H", state, 83) == ((84,104,128,148,29) if case == 1 else (0,)*5)
        print(f"    {{{case}, {timer}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
