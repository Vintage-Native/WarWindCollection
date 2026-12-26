#!/usr/bin/env python3
"""Generate repair_refs.inc from Level 1 R orders through event 20."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u, target = 0x50451c, 0x4ea818, 0x5044a0+124*671
car, house = 0x4e9828, 0x503f28+7*5
setup += poke(t,14,1) + poke(0x4b2640,1,2) + poke(0x4b274c,1,2)
ranges = [(t,124),(u,4),(u+12,108),(target,124),(car,4),(car+12,28),(house,7),
          (0x4b60ec,6),(0x4b6156,2),(0x4b6168,12),(0x4b2640,2),(0x4b274c,2),
          (0x4b264c,1),(0x4b2659,5),(0x4b33b8,4),(0x5424b8,4),(0x4da378,368),
          (0x544124,24),(0x5441e1,4),(0x4b3ae4,4),(0x5425b8,9*32),(0x57a990,0x4800),
          (0x5441a1,4),(0x5441a1+257,4),(0x5441a1+514,4)]
sample = "".join(emit(a,n) for a,n in ranges)
# Every allocated Thing through the new foundation, previous and next house.
sample += "mov $0x5044db,%esi; mov $672,%ebx; movw $0xe9,%dx; 7: mov $4,%ecx; rep outsb; add $120,%esi; dec %ebx; jnz 7b\n"
sample += emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = tick + sample + (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                         f"mov ${crc},%ebx; call *%ebx;\n") + output
# Kind, subtype, HP, funds and final timer. Click the top left cell.
for kind, sub, hp, funds, end, *owners in [
        (0,0,0,5000,10),(3,0,150,5000,10),(3,3,1,5000,10),(1,0,1000,5000,10),
        (3,0,1,5000,340),(3,0,149,2,48),(3,0,145,3,48),(3,1,197,4,60),(3,2,97,1,60),
        (1,0,995,5000,65),(1,0,999,2,60),(1,0,990,3,60),(1,0,0,4,60),(3,0,0,4,60),
        (1,0,0,4,60,2),(1,6,0,4,60,3),(1,0,1,4,60,2),(1,0,0,1,60,2)]:
    owner = owners[0] if owners else 1
    body = setup + poke(0x544124,funds,4) + tick*2
    if kind == 3:
        body += f"push $10588;mov $1,%eax;mov ${sub},%edx;mov $101,%ebx;xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n"
        body += poke(car+21,hp,1)
    elif kind == 1:
        body += f"push ${owner};mov ${sub},%eax;mov $28,%edx;mov $55,%ebx;xor %ecx,%ecx;mov $0x44ba34,%esi;call *%esi\n"
        body += poke(house+2,hp,2)
    point = 396 | (204<<16)
    body += key(0x100,ord("R"),1) + sample + frame
    body += key(0x200,0,point) + key(0x201,1,point) + key(0x202,0,point) + sample
    body += f"mov ${end-3},%eax;8:push %eax\n" + frame + "pop %eax;dec %eax;jnz 8b\n"
    data = memoryview(o["present"](body,archive,level=level))
    size = sum(n for a,n in ranges) + 672*4 + 0x3000
    print(f"    {{{kind}, {sub}, {hp}, {funds}, {end}, {owner}, {{{{")
    for step in range(1,end+1):
        state, data = data[:size],data[size:]
        if step == 1:
            assert struct.unpack_from("<3H",state,399) == (49,5,9)
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        pixels = 0
        if step not in (1,3):
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
        print(f"        {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{zlib.crc32(state[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},",flush=True)
