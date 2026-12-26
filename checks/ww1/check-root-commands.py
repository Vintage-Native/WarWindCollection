#!/usr/bin/env python3
"""Level 1 root commands 22 (J) and 23 (player mode), through the mission timer."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, front = o["camera_setup"](1, (276,252), side=0)
poke, emit, loaded = (o[k] for k in ("poke","emit","loaded"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
setup += poke(0x4b2640,1,2) + poke(0x4b274c,1,2) + poke(0x544135,1,1)
ranges = [(0x4b60ec,36),(0x4b6156,2),(0x4b6168,12),(0x4b2640,2),(0x4b274c,2),
          (0x544192,2),(0x4b6564,4),(0x4b264c,1),(0x4b271c,12),(0x544016,90),
          (t,124),(u,4),(u+12,108),(0x4b3ae4,4),(0x5425b8,144),(0x542530,4)]
sample = "".join(emit(a,n) for a,n in ranges)
sample += f"""
    mov {u+4},%esi
    test %esi,%esi
    setnz %al
    mov $0xe9,%dx
    out %al,%dx
    jz 1f
    mov $8,%ecx
    rep outsb
    jmp 2f
1:  xor %eax,%eax
    mov $8,%ecx
3:  out %al,%dx
    loop 3b
2:
"""
crc, output = loaded["install_crc"]()
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
for addr,length in [(0x57a990,0x4800),(0x4f1f28,0x12000)]:
    sample += f"mov $-1,%eax;mov ${addr},%esi;mov ${length},%ecx;mov ${crc},%ebx;call *%ebx\n"+output
sample += f"mov $-1,%eax;mov {front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n"+output
size = sum(n for _,n in ranges) + 25

def click(x,y,right=False):
    return [(0x200,x,y),(0x204 if right else 0x201,x,y),(0x205 if right else 0x202,x,y)]

def run(sub, events):
    body = setup + poke(t,sub,1)
    for msg,x,y in events:
        if not msg:
            body += tick
        elif msg == 0x100:
            body += key(msg,x,1)
        else:
            body += key(msg,1 if msg==0x201 else 2 if msg==0x204 else 0,x|(y<<16))
        body += sample
    data = o["present"](body,archive,level=level)
    assert len(data)==size*len(events), (len(data),size)
    print(f"    {{{sub}, {{")
    for msg,x,y in events:
        raw,data = data[:size],data[size:]
        pixels, = struct.unpack_from("<I",raw,size-4)
        print(f"        {{{msg:#x}, {x}, {y}, 0x{zlib.crc32(raw[:-4]):08x}, 0x{pixels:08x}}},")
    print("    }},")

idle = [(0,0,0)]
for slot in range(4):
    x = 381 + 24*slot
    run(12, idle*2 + click(276,252,True) + [(0x200,479,250)] + idle + click(479,250)
        + [(0x200,x,276)] + idle + click(x,276) + idle*2)
for x,y,frames in [(420,252,46),(276,252,6),(530,136,100),(12,12,74)]:
    run(67,idle+[(0x100,ord('J'),0)]+idle+click(x,y)+idle*frames)
