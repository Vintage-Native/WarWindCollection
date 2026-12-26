#!/usr/bin/env python3
"""Generate unit_click_refs.inc for level 1 unit target orders."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
# Height zero uses the original worker. For the range cases the
# sprite represents a house only while the button messages run.
for actor, hotkey, height in ((2, True, 0), (3, True, 0), (3, False, 0),
                              (3, True, 2), (3, True, 3), (3, True, 5), (3, True, 6)):
    for space in (False, True):
        body, archive, level, front = o["camera_setup"](1, (300,240), side=0)
        body += poke(0x4b2640, actor, 2) + poke(0x4b274c, actor, 2)
        a = 0x5044a0 + 124*actor
        slot = 0x4ea7a0 + 120*(21+actor)
        point = 276 | 252<<16
        body += o["menu"]["pointer"](0x200,(276,252)) + tick*3
        ranges = [(a,124), (slot,120), (t,124), (u,4), (u+12,108), (0x4b265a,4), (0x4b60ec,4)]
        sample = "".join(emit(p,n) for p,n in ranges)
        sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
        crc, output = loaded["install_crc"]()
        sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                   f"mov ${crc},%ebx; call *%ebx;\n") + output
        live = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
        body += live
        for repeat in range(2):
            if hotkey:
                body += key(0x100, ord('A'), 1)
            body += poke(0x388608, 0x8000 if space else 0, 4)
            if actor == 3:
                body += poke(t+24, 2, 1)
            if height:
                body += poke(t, 0x100, 2) + poke(0x4b5e4c+7, height, 1)
                body += poke(0x4b3c45+32*18, 1, 1)
            body += key(0x201, 1, point) + key(0x202, 0, point) + live
            if actor == 3:
                body += poke(t+24, 1, 1)
            if height:
                body += poke(t, 0x20c, 2) + poke(0x4b5e4c+7, 4, 1)
                body += poke(0x4b3c45+32*18, 5, 1)
            body += poke(0x388608, 0, 4)
        body += (tick + sample)*40
        data = o["present"](body, archive, level=level, space=True)
        size = sum(n for p,n in ranges)
        for i in range(43):
            start = i*(size+8)
            state = bytearray(data[start:start+size])
            rng, frame = struct.unpack_from('<II',data,start+size)
            if i in (1, 2):
                assert state[145] == (114 if space else 1)
                assert struct.unpack_from('<H', state, 126)[0] == 1
                assert struct.unpack_from('<HH', state, -8) == ((1,20) if actor == 3 else (0,0))
                if height:
                    # End rows 59 and 61 are in range. A house spanning
                    # both limits (57..62) has neither endpoint in range.
                    route = height in (2, 6)
                    assert bool(struct.unpack_from('<I', state, 128)[0]) == route
                    assert struct.unpack_from('<I', state, 208)[0] == ((24 | 57<<16) if route else 0)
            for pos in (128,132):
                struct.pack_into('<I',state,pos,bool(struct.unpack_from('<I',state,pos)[0]))
            print(f"    {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{frame:08x}}},")
