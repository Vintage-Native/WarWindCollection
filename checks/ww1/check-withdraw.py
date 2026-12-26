#!/usr/bin/env python3
"""Generate withdraw_refs.inc from Level 1 root T and N (orders 92 and 9)."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
house = 0x503f28+7*5
setup += poke(t,14,1) + poke(0x4b2640,1,2) + poke(0x4b274c,1,2)
t4, u4 = 0x5044a0+124*4, 0x4ea7a0+120*25
ranges = [(t4,124),(u4,4),(u4+12,108),(t,124),(u,4),(u+12,108),(0x4b60ec,36),(0x4b6156,2),(0x4b6168,12),
          (0x4b2640,2),(0x4b274c,2),(0x4b264c,1),(0x4b2659,5),(0x4b33b8,4),
          (0x5424b8,4),(0x4da378,368),(0x544124,8),(0x544124+257,8),
          (0x4b271c,12),(0x544016,90),(0x4b3ae4,4),(0x5425b8,9*32)]
sample = "".join(emit(a,n) for a,n in ranges)
for slot in (u+22,u+24,u4+22,u4+24):
    sample += f"movzwl {slot},%esi; imul $124,%esi; add $0x5044a0,%esi; mov $124,%ecx; movw $0xe9,%dx; rep outsb\n"
sample += emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = tick + sample + (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                         f"mov ${crc},%ebx; call *%ebx;\n") + output
cases = [(1,5000,1000),(1,1,1000),(1,128,1000),(1,0,1000),
                         (2,5000,1000),(2,17,1000),(1,5000,0),(1,1,1000,4),(1,5000,1000,4)]
# N after two T presses, with an optional second house for the worker's side.
cases += [(1,5000,1000,0,1),(1,1,1000,4,1),(1,5000,1000,4,1),
          (2,5000,1000,0,1),(2,5000,1000,0,2),(2,17,1000,0,2),
          (2,5000,1000,4,2),(1,0,1000,0,1)]
for owner, funds, hp, *options in cases:
    members = options and options[0]
    delivery = options[1] if len(options)>1 else 0
    body = setup + poke(0x544124+257*(owner-1),funds,4)
    if members:
        body += poke(t+69,4,2) + poke(t4+67,1,2) + poke(t4,14,1)
    body += f"push ${owner};xor %eax,%eax;mov $24,%edx;mov $57,%ebx;xor %ecx,%ecx;mov $0x44ba34,%esi;call *%esi\n"
    body += poke(house+2,hp,2)
    if delivery == 2:
        body += "push $1;xor %eax,%eax;mov $28,%edx;mov $55,%ebx;xor %ecx,%ecx;mov $0x44ba34,%esi;call *%esi\n"
        body += poke(house+7+2,1000,2)
    body += tick*2
    body += (key(0x100,ord("T"),1) + sample + frame*2)*2
    timers = 80 if delivery else 2
    body += key(0x100,ord("N" if delivery else "T"),1) + sample
    body += f"mov ${timers},%eax;8:push %eax\n" + frame + "pop %eax;dec %eax;jnz 8b\n"
    data = memoryview(o["present"](body,archive,level=level))
    size = sum(n for a,n in ranges) + 496 + 0x3000
    print(f"    {{{owner}, {funds}, {hp}, {int(bool(members))}, {delivery}, {{{{")
    for step in range(7+timers):
        state, data = data[:size],data[size:]
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        pixels = 0
        if step not in (0,3,6):
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
        print(f"        {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{zlib.crc32(state[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},",flush=True)
