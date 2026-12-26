#!/usr/bin/env python3
"""Door and wall construction and research requests in Levels 72 and 3."""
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
observe = poke(base,0,4)
for i,(site,target) in enumerate(((0x491a3f,0x48df78),(0x491c97,0x48de10),(0x49073e,0x48f3c4))):
    # The first two calls take the player in EAX. The third also
    # reads the two caller-local copies through EDX and EBX.
    args = "mov (%edx),%edx;mov (%ebx),%ebx" if i == 2 else "xor %edx,%edx;xor %ebx,%ebx"
    hook = probe.assemble(f"""
        pushfl
        pushal
        mov {base},%esi
        cmp $0x1800,%esi
        jae 1f
        add ${base+4},%esi
        {args}
        movl ${site},(%esi)
        mov %eax,4(%esi)
        mov %edx,8(%esi)
        mov %ebx,12(%esi)
        addl $16,{base}
    1:  popal
        popfl
        push ${target}
        ret
    """)
    assert site+5+struct.unpack("<i",probe.get(site+1,4))[0] == target
    entry = 0x388900 + 0x100*i
    observe += write(entry,hook) + poke(site+1,(entry-site-5)&0xffffffff,4)


def replay(mission, side, steps):
    body,archive,level,_ = o["camera_setup"](mission,(320,240),side)
    body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
    fields = [(0x542530,4),(0x4b3ae4,4),(0x4b274e,6)]
    for k in (2,3,4,5):
        q,a = 0x5440f8 + (k-1)*257,0x587b0a + k*0x7628
        fields += [(a,8),(q+42,1),(q+44,12),(q+60,6),(q+85,40),(q+144,8)]
        fields += [(a+74+11*task,2) for task in range(32,37)]
    if mission == 72:
        for id,slot in ((301,103),(302,104)):
            t,u = 0x5044a0 + 124*id,0x4ea7a0 + 120*slot
            fields += [(t,41),(u,4),(u+12,30),(u+84,22)]
    sample = emit(base,4) + f"mov {base},%ecx;mov ${base+4},%esi;mov $0xe9,%dx;rep outsb\n"
    sample += "".join(emit(at,n) for at,n in fields)
    sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    crc, output = loaded["install_crc"]()
    for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
        sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    size = 16 + sum(n for _,n in fields)
    body += observe + write(0x38ad00,probe.assemble(sample+"ret\n"))
    last = 0
    for step in steps:
        count = step-last-1
        if count:
            body += f"mov ${count},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
        body += poke(base,0,4) + tick + "mov $0x38ad00,%esi;call *%esi\n"
        last = step
    data = o["present"](body,archive,level=level,timeout=2400)
    print(f"constexpr EdgeSample edge_samples_{mission}[]{{")
    for step in steps:
        count, = struct.unpack_from("<I",data)
        assert count < 0x1800 and not count%16
        calls = data[4:4+count]
        block,data = data[4+count:4+count+size],data[4+count+size:]
        assert struct.unpack_from("<I",block)[0] == step
        values = [zlib.crc32(calls),zlib.crc32(block[:-16]),*struct.unpack_from("<4I",block,size-16)]
        print(f"    {{{step}," + ",".join(hex(i) for i in values) + "},")
    print("};",flush=True)
    assert not data


replay(72,2,(*range(1,17),32,40,80,100,160,200,240,320,400,500,640,800,1000,1200,1500,2000,2500,3000))
replay(3,0,(1,2,20,100,400,800,1200,1600,2000,2500,3000,3500,4000,4500,5000,6000,7000,
            8000,9000,10000,11000,12000,13000,14000,15000,15300,*range(15332,15345),15400,15500,16000))
