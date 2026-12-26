#!/usr/bin/env python3
"""Generate upgrade_refs.inc for Level 1 I and the five faction-priced upgrades."""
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
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
size = sum(n for _, n in ranges) + 4
frame = emit(loaded["PRESENTED_PIXELS"], 307200)
cases = [(race, bit, 24, 10000) for race in range(4) for bit in range(5)]
cases += [(0,0,24,74),(0,0,24,75),(0,0,29,10000),(1,1,29,149),(3,4,29,125)]
flags = (1, 2, 4, 16, 8)
cases += [(bit % 4, bit, 24, 10000, 31 ^ flags[bit]) for bit in range(5)]
for race, bit, x, funds, *prior in cases:
    learned = prior[0] if prior else 0
    letter = "SEVPR"[bit]
    body = setup + poke(t, 14 + 10*race, 1) + poke(0x544122, race, 1)
    body += poke(0x544188, 0xffffffff, 4) + poke(0x544137, 1, 1) + poke(0x544138, 1, 1)
    body += poke(0x544159, 1, 1) + poke(0x544192, 1, 2)
    body += poke(0x544124, funds, 4) + poke(u+35, learned, 1)
    body += "mov $49,%eax;mov $0x44a778,%esi;call *%esi\n"
    body += poke(h, 6*race + 4, 1) + poke(h+24, 1, 1) + poke(h+4, x | (57 << 16), 4)
    body += poke(0x5441a1, 49, 2) + poke(h+61, 0, 2)
    body += f"mov $49,%eax;mov ${x},%edx;mov $57,%ebx;mov $0x44b99c,%esi;call *%esi\n"
    body += key(0x100, ord("I"), 1) + tick + sample + frame
    body += key(0x100, ord(letter), 1) + sample
    end = 246 if x == 24 else 315
    frames = {2,3,240,241,242,243,end}
    if x != 24:
        frames.update((5,11,41,47,51,52,53,54,55,291,292,293,294))
    at = 1
    for stop in sorted(frames):
        if stop > at + 1:
            body += f"mov ${stop-at-1},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"
        body += tick + sample + frame
        at = stop
    data = memoryview(o["present"](body, archive, level=level, timeout=240))
    print(f"    {{{race}, {bit}, {ord(letter)}, {x}, {funds}, {end}, {{")
    for i in range(end+1):
        state, data = data[:size], data[size:]
        pixels = 0
        if i == 0 or i >= 2 and i in frames:
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        if i == 0:
            mask, = struct.unpack_from("<I", state, 110+8+14+2)
            assert mask == (1 << bit if learned else 31), (race, bit, mask)
        if i == end:
            assert state[21] == 0 and not state[54]
            assert state[35] == (learned if funds in (74,149) else learned | flags[bit])
        print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }, 0, 0, %d}," % learned, flush=True)
