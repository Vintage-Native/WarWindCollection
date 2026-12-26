#!/usr/bin/env python3
"""Level 52 group assignment and the two hidden unit variants."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,emit,poke,probe = (o[k] for k in ("loaded","emit","poke","probe"))
call,tick = loaded["call"],loaded["timer_tick"]()
write = loaded["startup"]["poke_bytes"]
base = 0x38c400
# Record EAX thing, EDX loop and EBX sound before 0x47c264. Keep the
# return address in place since the sound call can leave stack values.
hook = probe.assemble(f"""
    pushfl
    pushal
    mov {base},%esi
    cmp $0x1c00,%esi
    jae 1f
    add ${base+4},%esi
    mov %eax,(%esi)
    mov %edx,4(%esi)
    mov %ebx,8(%esi)
    addl $12,{base}
1:  popal
    popfl
    push $0x47c264
    ret
""")
observe = write(0x388900,hook) + poke(base,0,4)
for site in (0x45c16b,0x45c1e1):
    assert site+5+struct.unpack("<i",probe.get(site+1,4))[0]==0x47c264
    observe += poke(site+1,(0x388900-site-5)&0xffffffff,4)

opening,archive,level,_ = o["camera_setup"](52,(320,240),3)
opening += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
t,u = 0x5044a0 + 124*1085,0x4ea7a0 + 120*152
fields = [(0x542530,4),(0x4b3ae4,4),(t,41),(u,4),(u+12,30),(u+84,22),
          (0x5044a0+124*1200,41),(0x544134,6),(0x4b274e,6)]
sample = emit(base,4) + f"mov {base},%ecx;mov ${base+4},%esi;mov $0xe9,%dx;rep outsb\n"
sample += "".join(emit(at,n) for at,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 16 + sum(n for _,n in fields)
# The second control replaces only the subtype just before the same assignment.
for variant in (0,1):
    body = opening + observe + write(0x38ad00,probe.assemble(sample+"ret\n"))
    steps = (1,2,100,400,800,1200,1600,1800,2000,2100,2150,2160,*range(2169,2190),2195,2200,2210,2250,2300,2400,2500)
    if variant:
        steps = (1,2172,*range(2173,2190),2195,2200,2210,2250)
    last = 0
    for step in steps:
        count = step-last-1
        if count:
            body += f"mov ${count},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
        if variant and step == 2173:
            body += poke(t,7,1)
        body += poke(base,0,4) + tick + "mov $0x38ad00,%esi;call *%esi\n"
        last = step
    data = o["present"](body,archive,level=level,timeout=1000)
    print(f"constexpr GroupRevealSample group_reveal_{variant}[]{{")
    for step in steps:
        count, = struct.unpack_from("<I",data)
        calls = data[4:4+count]
        block,data = data[4+count:4+count+size],data[4+count+size:]
        assert struct.unpack_from("<I",block)[0] == step
        if step <= 2173:
            assert struct.unpack_from("<H",block,10)[0] == 152
        if step == 2173:
            assert calls == struct.pack("<3I",t,0,0x8002008d-variant), calls.hex()
        values = [zlib.crc32(calls),zlib.crc32(block[:-16]),*struct.unpack_from("<4I",block,size-16)]
        print(f"    {{{step}," + ",".join(hex(i) for i in values) + "},")
    print("};")
    assert not data
