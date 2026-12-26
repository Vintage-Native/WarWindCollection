#!/usr/bin/env python3
"""Level 1 scheduled inn release, right-click selection and H. Emit inn_selection_refs.inc."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
setup += ("push $1;mov $1,%eax;mov $28,%edx;mov $55,%ebx;xor %ecx,%ecx;"
          "mov $0x44ba34,%esi;call *%esi\n") + poke(0x503f28+7*5+2,1000,2)
t, u = 0x5044a0+124*7, 0x4ea7a0+120*4
ranges = [(t,40),(t+55,24),(u,4),(u+12,108),(0x4b2640,2),(0x4b274c,2),
          (0x4b60ec,36),(0x544124,4),(0x544136,1),(0x54418e,8),(0x57f1f0,4),
          (0x4b264c,1),(0x4b265a,4),(0x4b33ac,16),(0x4b6156,2),(0x4b6168,12),
          (0x4da378,368),(0x57a990,0x4800)]
ranges += [(0x4f1f28+2*(192*y+28),12) for y in range(55,61)]
sample = "".join(emit(a,n) for a,n in ranges) + emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = sample + (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
                  f"mov ${crc},%ebx; call *%ebx;\n") + output
point = 400 | 232<<16
for funded in (False,True):
    body = setup
    previous = 0
    for timer in (1,383,384,385,767,768,769,785):
        body += f"mov ${timer-previous},%eax;8:push %eax;\n" + tick + "pop %eax;dec %eax;jnz 8b\n" + frame
        previous = timer
    if funded:
        body += poke(0x544124,5000,4) + poke(0x544136,3,1)
    body += o["menu"]["pointer"](0x200,(400,232)) + key(0x204,2,point) + tick + frame
    body += key(0x205,0,point) + sample + tick + frame
    body += key(0x100,ord("H"),1) + sample + (tick + frame)*3
    data = memoryview(o["present"](body, archive, level=level))
    size = sum(n for _,n in ranges) + 0x3000
    print("    {{")
    for step in range(15):
        state, data = data[:size],data[size:]
        if step == 4:
            assert state[1] == 0
        if step == 5:
            assert struct.unpack_from("<BBHHH",state) == (15,2,4,29,56) and state[16] == 0
        if step == 9:
            assert struct.unpack_from("<HH",state,176) == (7,7) and state[16] == 5
            assert struct.unpack_from("<I",state,190)[0] == 0x60000
        if step == 11:
            assert state[16] == (129 if funded else 1)
            assert struct.unpack_from("<HH",state,4) == ((30,59) if funded else (29,56))
            assert struct.unpack_from("<I",state,216)[0] == (3800 if funded else 0)
        rng, = struct.unpack_from("<I",data)
        data = data[4:]
        pixels = 0
        if step not in (9,11):
            pixels, = struct.unpack_from("<I",data)
            data = data[4:]
        print(f"        {{0x{zlib.crc32(state[:-0x3000]):08x}, 0x{zlib.crc32(state[-0x3000:]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }},",flush=True)
