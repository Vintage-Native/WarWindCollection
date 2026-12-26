#!/usr/bin/env python3
"""Generate house_click_refs.inc for level 9 pursuit."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()

# Unit 117, house 169 and the scripted gatherer 23. Ignore heap addresses.
a, h, worker = [0x5044a0 + 124*n for n in (117, 169, 23)]
u, w = [0x4ea7a0 + 120*n for n in (60, 18)]
slot = 0x503f28 + 12*7
ranges = [(a,40), (a+55,24), (u,4), (u+12,108), (h,40), (slot,7),
          (worker,40), (w,4), (w+12,108), (0x4b265a,4), (0x4b60ec,4),
          (0x4b3ae4,4), (0x5425b8,6750), (0x57a990,0x4800)]
for space in (False, True):
    body, archive, level, front = o["camera_setup"](9, (300,240), side=1)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += poke(0x5440e4,90,1) + poke(0x5440e5,92,1)
    body += poke(0x4b2640,117,2) + poke(0x4b274c,117,2) + poke(0x4b266d,1,1)
    for row in range(44,56):
        body += poke(0x545190 + 12*row + 4, 0, 4)
    body += poke(0x5440e2, 45 | 46<<8, 2) + loaded["call"](0x41913c, 1)
    sample = "".join(emit(address, size) for address, size in ranges)
    for ptr in (u+4, u+8, w+4, w+8):
        sample += (f"mov {ptr},%eax; test %eax,%eax; jz 6f; mov (%eax),%eax; "
                   "6: mov %eax,0x38860c;\n") + emit(0x38860c,4)
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
    crc, output = loaded["install_crc"]()
    sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
               f"mov ${crc},%ebx; call *%ebx;\n") + output
    live = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
    point = 252 | 348<<16
    body += tick*3 + o["menu"]["pointer"](0x200,(252,348)) + live
    body += key(0x100, ord('A'), 1) + poke(0x388608, 0x8000 if space else 0, 4)
    body += key(0x201,1,point) + key(0x202,0,point) + live + poke(0x388608,0,4)
    body += "mov $80,%eax; 8: push %eax; " + tick + sample + "pop %eax; dec %eax; jnz 8b;\n"
    data = o["present"](body, archive, level=level, space=True)
    size = sum(n for _, n in ranges) + 16
    for i in range(82):
        start = i*(size+8)
        state = data[start:start+size]
        rng, frame = struct.unpack_from('<II', data, start+size)
        if i == 1:
            assert struct.unpack_from('<H',state,66)[0] == 169
            assert state[77] == (114 if space else 1)
        if i in (0,31,48) and not space:
            assert struct.unpack_from('<H', state,218)[0] == {0:550,31:544,48:537}[i]
        print(f"    {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{frame:08x}}},")
