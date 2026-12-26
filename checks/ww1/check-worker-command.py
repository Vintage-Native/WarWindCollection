#!/usr/bin/env python3
"""Generate worker_refs.inc from Level 1 root W (order 96)."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x5044a0+124*2, 0x4ea7a0+120*23
setup += poke(0x4b2640,2,2) + poke(0x4b274c,2,2)
t4, u4 = 0x5044a0+124*4, 0x4ea7a0+120*25
ranges = [(t4,124),(u4,4),(u4+12,108),(t,124),(u,4),(u+12,108),(0x4b60ec,36),(0x4b6156,2),(0x4b6168,12),
          (0x4b2640,2),(0x4b274c,2),(0x4b264c,1),(0x4b2659,5),(0x4b33b8,4),
          (0x5424b8,4),(0x4da378,368),(0x544124,257),(0x544124+257,8),
          (0x4b271c,12),(0x544016,90),(0x4b3ae4,4),(0x5425b8,9*32),
          (0x4b26d0,2),(0x57a990,0x4800),(0x5044a0+124*3+63,4)]
sample = "".join(emit(a,n) for a,n in ranges)
sample += emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = tick + sample + (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                         f"mov ${crc},%ebx; call *%ebx;\n") + output
# Subtypes 18, 28, 38 and 48 share category 7. Bit 4 in Thing+16
# designates the command actor. With no actor the head supplies the race.
for other, actor, enabled, state in [(0,0,1,0),(28,0,1,0),(28,4,1,0),(38,4,1,0),
                                     (48,4,1,0),(28,2,1,0),(28,4,0,0),(0,0,1,2)]:
    body = setup + poke(0x544138,enabled,1) + poke(t+37,7,1)
    body += f"orb ${5 if actor==2 else 1},{t+16}\n"
    if other:
        body += poke(t+69,4,2) + poke(t4+67,2,2) + poke(t4,other,1) + poke(t4+37,7,1)
        body += f"orb ${5 if actor==4 else 1},{t4+16}\n"
    if state:
        body += poke(u+21,state,1)
    body += key(0x100,ord("W"),1) + sample + frame*3
    data = memoryview(o["present"](body,archive,level=level))
    size = sum(n for a,n in ranges) + 0x3000
    print(f"    {{{other}, {actor}, {enabled}, {state}, {{{{")
    for step in range(4):
        block, data = data[:size],data[size:]
        if not step:
            target = other-5 if actor == 4 else 13
            expected = (target if enabled and not state else 18, target if other and enabled else other or 18)
            assert (block[236],block[0]) == expected, (other,actor,enabled,state,block[236],block[0],expected)
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        pixels = 0
        if step:
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
        print(f"        {{0x{zlib.crc32(block[:-0x3000]):08x}, 0x{zlib.crc32(block[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},",flush=True)
