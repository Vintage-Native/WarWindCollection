#!/usr/bin/env python3
"""Level 64 local contact with two prepared kind 8 neighbors."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,emit,poke,probe = (o[k] for k in ("loaded","emit","poke","probe"))
call,tick = loaded["call"],loaded["timer_tick"]()
write = loaded["startup"]["poke_bytes"]
body,archive,level,_ = o["camera_setup"](64,(320,240),1)
body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)

# Observe command 108 at its call to 0x47c92c.
sounds = 0x38ce00
sound_hook = 0x388a00
tap = probe.assemble(f"""
    pushfl;pushal
    mov {sounds},%esi
    add ${sounds+4},%esi
    mov %eax,(%esi)
    mov %edx,4(%esi)
    addl $8,{sounds}
    popal;popfl
    push $0x47c92c
    ret
""")
assert 0x48bc5f+struct.unpack("<i",probe.get(0x48bc5b,4))[0] == 0x47c92c
body += write(sound_hook,tap)+poke(0x48bc5b,(sound_hook-0x48bc5f)&0xffffffff,4)+poke(sounds,0,4)

fields = [(0x542530,4),(0x4b274c,6),(0x4b264c,1),(0x5440f8+60,98),
          (0x5440f8+169,8),(0x5440f8+233,6),(0x5425b8,0x1a5e)]
for n,slot in ((75,48),(77,50),(253,16),(263,54)):
    t,u = 0x5044a0+124*n,0x4ea7a0+120*slot
    fields += [(t,41),(t+59,12),(u,4),(u+12,108)]
sample = "".join(emit(a,n) for a,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc,output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = sum(n for _,n in fields)+16
body += write(0x38ad00,probe.assemble(sample+"ret\n"))

def move(n,x,y):
    # 0x42e140 takes AX id, EDX source address and EBX destination address, RET.
    return f"""
        push ${x+(y<<16)}
        mov %esp,%ebx
        mov ${0x5044a4+124*n},%edx
        mov ${n},%eax
        mov $0x42e140,%esi
        call *%esi
        add $4,%esp
    """

for step in range(1,8):
    if step == 3:
        body += poke(0x5044b8+124*253,9,1) + poke(0x5044b8+124*263,10,1)
        body += move(253,8,176) + move(263,3,176)
    if step == 4:
        body += move(253,8,175)
    if step == 5:
        body += move(263,3,177)
    body += tick + emit(sounds,12) + poke(sounds,0,4)
    body += emit(0x5044b8+124*253,1)+emit(0x5044b8+124*263,1)
    body += "mov $0x38ad00,%esi;call *%esi\n"
data = o["present"](body,archive,level=level)
for step in range(1,8):
    length,actor,resource,a,b = struct.unpack_from("<IIIBB",data)
    assert (a,b) == ((2,2) if step<3 else (9,10) if step==3 else (1,10) if step==4 else (1,1))
    if step in (4,5):
        assert (length,actor,resource) == (8,0x5044a0+124*(75 if step==4 else 77),0x800201f0)
    else:
        assert not length
    sample,data = data[14:14+size],data[14+size:]
    values = (actor if length else 0,zlib.crc32(sample[:-16]),*struct.unpack_from("<4I",sample,size-16))
    print("    {" + ",".join(map(hex,values)) + "},")
assert not data
