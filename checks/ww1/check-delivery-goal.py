#!/usr/bin/env python3
"""Generate delivery_goal_refs.inc for missing state 9 coordinates."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
for variant in range(3):
    body, archive, level, front = o["camera_setup"](1, (300,240), side=0)
    body += poke(t,14,1)
    body += loaded["call"](0x41913c,1) + o["menu"]["pointer"](0x200,(276,252)) + tick*3
    pos = 276 | 252<<16
    body += key(0x201,1,pos) + key(0x202,0,pos) + tick
    body += o["menu"]["pointer"](0x200,(300,252)) + tick
    ranges = [(t,124),(u,120),(0x4da378,376),(0x4b2640,2),(0x4b274c,2),(0x4b264c,1),
              (0x4b3ae4,4),(0x5425b8,6750),(0x544d10,0x480),(0x57a990,0x4800),(0x5044a0+124*671,124),
              (0x5044a0+124*7,124),(loaded["MINIMAP"],0x3000)]
    sample = "".join(emit(p,n) for p,n in ranges)
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
    crc, output = loaded["install_crc"]()
    sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
               f"mov ${crc},%ebx; call *%ebx;\n") + output
    live = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
    point = 300 | 252<<16
    body += live + key(0x201,1,point) + key(0x202,0,point)
    body += poke(u+21,9,1) + poke(u+2,16,2) + poke(u+84+2*(variant%2),255,2)
    if variant == 2:
        body += poke(t+24,2,1)
    body += live
    # Finishing the route resets both coordinates on timer seven.
    # Restore one valid coordinate before the next timer dispatches arrival.
    for count in (7, 168):
        if count == 168:
            body += poke(u+84, (25 | 255<<16) if variant == 1 else (255 | 57<<16), 4)
        body += f"mov ${count},%eax; 8: push %eax; " + tick + sample + "pop %eax; dec %eax; jnz 8b;\n"
    data = o["present"](body, archive, level=level)
    size = sum(n for p,n in ranges)
    for i in range(177):
        start = i*(size+8)
        state = bytearray(data[start:start+size])
        rng,frame = struct.unpack_from('<II',data,start+size)
        if i == 176:
            assert not state[244] and not any(state[612:620])
        if i == 8:
            assert state[145] == 9 and struct.unpack_from('<HH', state, 208) == (255,255)
        if i == 9:
            assert struct.unpack_from('<H', state, 612)[0] == (0 if variant == 2 else 159)
        if i == 16:
            assert state[145] == 0 and not any(state[126:128])
            assert bool(state[244]) == (variant != 2)
        for pos in (128,132):
            struct.pack_into('<I', state, pos, bool(struct.unpack_from('<I', state, pos)[0]))
        minimap = zlib.crc32(state[-0x3000:])
        print(f"    {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{minimap:08x}, 0x{rng:08x}, 0x{frame:08x}}},")
