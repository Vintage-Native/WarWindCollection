#!/usr/bin/env python3
"""Generate drop_unload_refs.inc from Level 1 D and U, through placement and redraw."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
poke, emit, loaded = (o[k] for k in ("poke", "emit", "loaded"))
t, u, c, object1 = 0x50451c, 0x4ea818, 0x4e9828, 0x5044a0+671*124
tick = loaded["timer_tick"]()
mouse = loaded["click_message"]


def click(x, y):
    p = x | (y << 16)
    return mouse(0x200, 0, p) + mouse(0x201, 1, p) + mouse(0x202, 0, p)


def item(slot, kind):
    return f"""
        mov ${kind},%eax; xor %edx,%edx; xor %ebx,%ebx; mov $37,%ecx
        mov $0x426cfc,%esi; call *%esi; mov %ax,{u+22+2*slot}
        imul $124,%eax,%eax; orb $32,0x5044b0(%eax)
    """


ranges = [(0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12), (0x4b2640, 2),
          (0x4b274c, 2), (0x4b264c, 1), (0x4b2659, 5), (0x4b33b8, 4),
          (0x5424b8, 4), (0x4c2c2d, 4), (t, 124), (u, 4), (u+12, 108),
          (c, 4), (c+12, 28), (object1, 248), (0x54413b, 4), (0x544199, 8),
          (0x4b3ae4, 4), (0x5425b8, 9*16)]
ranges += [(0x4f1f28+2*(192*y+23), 22) for y in range(53, 60)]
size = sum(n for a, n in ranges) + 4
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
frame = emit(loaded["PRESENTED_PIXELS"], 307200)
for case in range(10):
    vehicle = 4 <= case <= 6
    if vehicle:
        body = setup + tick * 2
        body += f"push $10588;mov $1,%eax;mov ${case-4},%edx;mov $101,%ebx;xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n"
        body += click(276, 264) + tick*2 + click(396, 192) + tick*24 + click(396, 192)
        x, y, key = 444, 204, "U"
    else:
        body = setup + poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
        if case == 7:
            body += poke(t, 32, 1) + item(1, 2)
        else:
            body += item(0, 1)
            if case in (3, 8, 9):
                body += item(1, 2)
        x, y, key = (348 if case == 1 else 276 if case in (2, 8, 9) else 300), 252, "D"
    body += tick + sample + frame + mouse(0x100, ord(key), 1) + sample + tick + sample + frame
    body += click(x, y) + sample
    if case in (8, 9):
        # Seal the eight neighbors after the in-place order. Leave west open in 9.
        for row in range(56, 59):
            for col in range(23, 26):
                if row == 57 and (col == 24 or (case == 9 and col == 23)):
                    continue
                body += f"andw $0x7ff,{0x4f1f28+2*(192*row+col)}; orw $0x6000,{0x4f1f28+2*(192*row+col)}\n"
    body += "mov $24,%eax;8:push %eax\n" + tick + sample + frame + "pop %eax;dec %eax;jnz 8b\n"
    data = memoryview(o["present"](body, archive, level=level))
    for step in range(28):
        state, data = data[:size], data[size:]
        if step == 1:
            assert struct.unpack_from("<3H", state) == (18 if vehicle else 17, 5, 3)
        pixels = 0
        if step not in (1, 3):
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        print(f"    {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
