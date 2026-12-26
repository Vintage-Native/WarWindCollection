#!/usr/bin/env python3
"""Generate transform_refs.inc for Level 1 U, training and local house exit."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
setup, archive, level, _ = o["camera_setup"](1, (300, 240), side=0)
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
key = loaded["click_message"]
tick = loaded["timer_tick"]()
t, u, h = 0x50451c, 0x4ea818, 0x5044a0 + 124*49
ranges = [(0x544124, 12), (u+12, 29), (u+84, 24), (u, 4), (t, 41),
          (0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12), (0x4b2640, 2),
          (0x4b274c, 2), (0x4b264c, 1), (0x4b271c, 12), (0x544016, 90),
          (0x4b3ae4, 4), (0x5425b8, 9*16), (0x4da378, 360), (0x4da4e8, 8)]
ranges += [(t+41,83),(u+41,43),(u+108,12),(0x544141,71),(0x5441a9,13*4),
           (0x57a990,0x4800),(loaded["MINIMAP"],0x3000)]
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
size = sum(n for _, n in ranges) + 4
frame = emit(loaded["PRESENTED_PIXELS"], 307200)
# Race, source category, menu choice, house x, funds, advanced.
cases = [(r,2,b,24,10000,0) for r in range(4) for b in range(4)]
cases += [(r,c,0,24,10000,0) for r in range(4) for c in (5,7,9)]
cases += [(r,c,0,24,10000,1) for r,c in enumerate((6,8,3,10))]
cases += [(0,2,b,29,10000,0) for b in range(4)]
cases += [(0,5,0,29,99,0),(0,2,0,24,149,0),(0,2,1,24,125,0),(0,6,0,29,10000,1)]
cases += [(0,2,1,29,10000,0,51),(0,2,1,29,10000,0,55)]
ai = 0x587b0a + 0x7628
for race, category, bit, x, funds, advanced, *loss in cases:
    remove = loss[0] if loss else 0
    record = sample
    length = size
    if remove:
        record += emit(0x5441a1,2) + emit(ai,4) + emit(ai+74,39*11)
        length += 6 + 39*11
    sub = 11 + 10*race + category
    letter = ord("WSMA"[bit]) if category == 2 else 0
    argument = (7,5,9,3)[bit] if letter else category+1
    site = 4 if advanced else (0,0,0,4,0,3,3,3,3,5,5)[argument]
    body = setup + poke(t,sub,1) + poke(0x544122,race,1) + poke(0x544188,0xffffffff,4)
    body += "".join(poke(0x544134+i,1,1) for i in range(6))
    body += "".join(poke(0x544141+12+10*race+i,20,1) for i in (1,4,6,8))
    if advanced:
        body += poke(0x4b66e8,3,4) + poke(u+35,31,1)
    body += poke(0x544124, funds, 4)
    body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n"
    body += poke(h, 6*race + site, 1) + poke(h+24, 1, 1) + poke(h+4, x | (57 << 16), 4)
    body += poke(0x5441a1, 49, 2) + poke(h+61, 0, 2)
    body += f"mov $49,%eax;mov ${x},%edx;mov $57,%ebx;mov $0x44b99c,%esi;call *%esi\n"
    body += key(0x100,ord("U"),1) + tick + record + frame
    if letter:
        body += key(0x100,letter,1)
    body += record
    delay = (0,0,0,80,1920,80,240,80,240,240,480,1920)[argument]
    if advanced and x != 24:
        delay = 480  # Travel uses row 13 instead of the current category plus one.
    end = delay + (75 if x == 29 else 8)
    frames = {2,3,delay,delay+1,delay+2,delay+3,end}
    if x == 29:
        frames.update((5,11,41,47,51,52,53,54,55,delay+51,delay+52,delay+53,delay+54))
    if remove:
        frames.update((remove-1,remove,remove+1))
    at = 1
    for stop in sorted(frames):
        if stop > at + 1:
            body += f"mov ${stop-at-1},%eax;8:push %eax\n" + tick + record + "pop %eax;dec %eax;jnz 8b\n"
        if stop == remove:
            body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n" + poke(0x5441a1,0,2)
            if remove == 51:
                body += poke(ai,0xffffffff,4)
                for slot, actor in ((0,1),(13,2),(38,1)):
                    body += poke(ai+74+11*slot,actor,2)
                body += f"orb $16,{t+21}\n"
                for delay in (20,30):
                    body += f"mov $1,%eax;mov ${delay},%edx;mov $12,%ebx;mov $0x426ef8,%esi;call *%esi\n"
        body += tick + record + frame
        at = stop
    data = memoryview(o["present"](body, archive, level=level, timeout=600))
    print(f"    {{{race}, {sub}, {letter}, {x}, {funds}, {end}, {site}, {advanced}, {{")
    for i in range(end+1):
        state, data = data[:length], data[length:]
        pixels = 0
        if i == 0 or i >= 2 and i in frames:
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }, %d}," % remove if remove else "    }},",flush=True)
