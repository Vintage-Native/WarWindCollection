#!/usr/bin/env python3
"""Generate group_click_refs.inc for level 1 unit target orders."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
actors = [(0x5044a0 + 124*i, 0x4ea7a0 + 120*slot) for i,slot in [(1,1),(2,23),(3,24)]]
target = 0x5044a0 + 6*124
# A, Control, middle member state, click on open ground, middle subtype 64.
cases = [
    (True, False, 0, False, False),
    (True, False, 19, False, False),
    (True, False, 85, False, False),
    (False, False, 0, False, False),
    (False, True, 0, False, False),
    (True, False, 0, True, False),
    (True, False, 19, True, False),
    (False, True, 0, False, True),
]
for hotkey, control, skip, ground, fallback in cases:
    pos = (444, 300) if ground else (348, 348)
    point = pos[0] | pos[1]<<16
    for space in (False, True):
        body, archive, level, front = o["camera_setup"](1, (300,240), side=0)
        body += poke(0x4b2640,1,2) + poke(0x4b274c,0x801,2)
        for i,(t,u) in enumerate(actors):
            body += poke(t+69, i+2 if i<2 else 0, 2)
        body += o["menu"]["pointer"](0x200, pos) + tick*3
        ranges = [(addr,size) for t,u in actors for addr,size in ((t,124),(u,120))]
        ranges += [(target,124),(0x4b265a,4),(0x4b60ec,4),(0x4b2640,2),(0x4b274c,2),(0x57a990,0x4800)]
        # Compare coordinates at each end of the route instead of heap addresses.
        sample = "".join(emit(p,n) for p,n in ranges)
        for _,u in actors:
            for link in (4,8):
                sample += (f"mov {u+link},%eax; test %eax,%eax; jz 6f; mov (%eax),%eax; "
                           "6: mov %eax,0x38860c;\n") + emit(0x38860c,4)
        sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
        crc, output = loaded["install_crc"]()
        sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                   f"mov ${crc},%ebx; call *%ebx;\n") + output
        live = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
        body += live
        if hotkey:
            body += key(0x100, ord('A'), 1)
        body += poke(0x388600,0x8000 if control else 0,4) + poke(0x388608,0x8000 if space else 0,4)
        body += poke(target+24,2,1) + poke(actors[1][1]+21,skip,1) + poke(0x4b3c45+32*18,1,1)
        # 0x42865c lacks the ordinary click's bit 7 gate at 0x428fbe.
        if ground and not skip:
            body += poke(actors[1][0]+16, 0, 1)
        if fallback:
            body += poke(actors[1][0], 64, 1)
        body += key(0x201,1,point) + key(0x202,0,point) + live
        body += poke(target+24,1,1) + poke(0x4b3c45+32*18,5,1)
        if ground and not skip:
            body += "orb $0x80,0x5045a8;\n"
        if fallback:
            body += poke(actors[1][0], 18, 1)
        if skip:
            body += poke(actors[1][1]+21,0,1)
        body += poke(0x388600,0,4) + poke(0x388608,0,4) + (tick+sample)*40
        data = o["present"](body, archive, level=level, control=True, space=True)
        size = sum(n for p,n in ranges) + 24
        for i in range(42):
            start = i*(size+8)
            state = bytearray(data[start:start+size])
            rng, frame = struct.unpack_from('<II',data,start+size)
            if i == 1:
                assert struct.unpack_from('<HH',state,856) == ((0,0) if ground else (6,20))
                assert state[145] == state[633] == (0 if ground else 114 if space else 1)
                assert state[389] == (0 if fallback else skip or state[145])
                assert struct.unpack_from('<HH',state,71) == (0,2)
                assert struct.unpack_from('<HH',state,559) == (1 if skip else 2,0)
                assert struct.unpack_from('<H',state,25)[0] == (0x2c5f if ground else 0x2b9a if control else 0x2ddb)
                if ground and not skip:
                    assert struct.unpack_from('<H',state,244+25)[0] == 0x2c5f
                if ground:
                    assert struct.unpack_from('<HH', state, -20) == (31,59)
                    assert struct.unpack_from('<HH', state, -4) == (30,60)
            for base in (0,244,488):
                for offset in (base+128,base+132):
                    struct.pack_into('<I',state,offset,bool(struct.unpack_from('<I',state,offset)[0]))
            print(f"    {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{frame:08x}}},")
