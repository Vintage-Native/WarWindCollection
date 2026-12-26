#!/usr/bin/env python3
"""Generate pause_order_refs.inc from Level 1 root Q (order 102)."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, _ = o["camera_setup"](1, (300,240), side=0)
poke, emit, loaded = (o[x] for x in ("poke","emit","loaded"))
key = loaded["click_message"]
t, u = 0x50451c, 0x4ea818
setup += poke(0x4b25a4,0x41fd58,4) + poke(0x4b2640,1,2) + poke(0x4b274c,1,2)
t4, u4 = 0x5044a0+124*4, 0x4ea7a0+120*25
ranges = [(t4,124),(u4,4),(u4+12,108),(t,124),(u,4),(u+12,108),(0x4b60ec,36),(0x4b6156,2),(0x4b6168,12),
          (0x4b2640,2),(0x4b274c,2),(0x4b264c,1),(0x4b2659,5),(0x4b33b8,4),
          (0x5424b8,4),(0x4da378,368),(0x544124,257),(0x544124+257,8),
          (0x4b271c,12),(0x544016,90),(0x4b3ae4,4),(0x5425b8,9*32),
          (0x4b26d0,2),(0x57a990,0x4800),(0x4b265e,1),(0x4b25a4,4)]
sample = "".join(emit(a,n) for a,n in ranges)
sample += emit(loaded["MINIMAP"],0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
frame = (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
         f"mov ${crc},%ebx; call *%ebx;\n") + output
# Log only order 102. Replay the five displaced bytes at 0x48a684.
stub = o["probe"].assemble("pushf;pushal;cmp $102,%bx;jne 1f;mov %esp,%esi;mov $32,%ecx;"
                           "mov $0xe9,%dx;rep outsb;1:popal;popf;push %esi;push %edi;"
                           "push %ebp;mov %esp,%ebp;push $0x48a689;ret")
hook = loaded["startup"]["poke_bytes"](0x388900,stub)
hook += poke(0x48a684,0xe9,1) + poke(0x48a685,(0x388900-0x48a689)&0xffffffff,4)
for group, actor in [(0,0),(1,0),(2,0),(2,4)]:
    initial = setup + f"orb ${5 if actor==1 else 1},{t+16}\n"
    if group:
        initial += poke(t+69,4,2) + poke(t4+67,1,2)
        if group == 2: initial += poke(t4+1,1,1)
        initial += f"orb ${5 if actor==4 else 1},{t4+16}\n"
    body = loaded["timer_tick"]() + key(0x100,ord("Q"),1) + sample + frame
    plain = o["present"](initial+body,archive,level=level)
    traced = o["present"](initial+hook+body,archive,level=level)
    dx = 0
    if traced != plain:
        assert traced[32:] == plain, (group,actor,len(traced)-len(plain),plain[-13:].hex())
        _,_,_,_,bx,dx,cx,ax = struct.unpack_from("<8I",traced)
        assert (ax,dx,bx,cx)==(1,actor or 1,102,1), (ax,dx,bx,cx)
    state = plain[:-0x3008]
    rng,pixels = struct.unpack("<II",plain[-8:])
    print(f"    {{{group}, {actor}, {dx}, {{0x{zlib.crc32(state):08x}, "
          f"0x{zlib.crc32(plain[-0x3008:-8]):08x}, 0x{rng:08x}, 0x{pixels:08x}}}}},",flush=True)
