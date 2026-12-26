#!/usr/bin/env python3
"""Generate spell_key_refs.inc from Level 1 C and the twenty spell shortcuts."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300, 240), side=0)
poke, emit, loaded = (o[x] for x in ("poke", "emit", "loaded"))
key = loaded["click_message"]
tick = loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + poke(u+39, 255, 1)
ranges = [(0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12), (0x4b2640, 2),
          (0x4b274c, 2), (0x4b264c, 1), (0x4b2659, 5), (0x4b33b8, 4),
          (0x5424b8, 4), (0x4b271c, 12), (0x4da378, 368), (t, 124),
          (u, 4), (u+12, 108), (0x4b3ae4, 4), (0x5425b8, 16*16)]
size = sum(n for a, n in ranges) + 4
observe = "".join(emit(a, n) for a, n in ranges)
observe += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
frame = tick + observe + emit(loaded["PRESENTED_PIXELS"], 307200)
costs = (10,10,10,30,60,15,35,60,30,5,5,45,25,60,40,20,10,85,25,60)
for bit, shortcut in enumerate("LBFMCFCBPLGTRMNSHIPU"):
    race = sum(bit >= start for start in (5,9,15))
    for mana in (costs[bit]-1, costs[bit]):
        body = setup + poke(t, 21+10*race, 1) + poke(0x544122, race, 1) + poke(u+18, mana, 1)
        body += key(0x100, ord("C"), 1) + frame + key(0x100, ord(shortcut), 1) + observe + frame
        targeted = mana == costs[bit] and bit not in (2,8,9,17,19)
        point = (276 if bit in (1,3,4,7,10,12,16,18) else 300) | (252 << 16)
        if targeted:
            body += key(0x200, 0, point) + key(0x201, 1, point) + key(0x202, 0, point)
        body += observe + frame * 5
        data = memoryview(o["present"](body, archive, level=level))
        print(f"    {{{race}, {mana}, '{shortcut}', {point if targeted else 0}, {{{{")
        for step in range(9):
            state, data = data[:size], data[size:]
            if step == 1:
                assert struct.unpack_from("<3H",state) == (50+bit if targeted else 0,5 if targeted else 1,4), bit
            pixels = 0
            if step not in (1,3):
                pixels, data = zlib.crc32(data[:307200]), data[307200:]
            print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
        assert not data
        print("    }}},", flush=True)
