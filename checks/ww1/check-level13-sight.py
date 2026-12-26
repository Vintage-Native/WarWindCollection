#!/usr/bin/env python3
"""Level 13 player 9 house sight, exploration and combat through timer 20,000."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,emit,poke,probe = (o[k] for k in ("loaded","emit","poke","probe"))
call,tick = loaded["call"],loaded["timer_tick"]()
write = loaded["startup"]["poke_bytes"]
body,archive,level,_ = o["camera_setup"](13,(320,240),1)
body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)

# At 0x44b22e EAX, EDX and EBX address the coarse corners and
# fine origin. Record the rectangles for owner 9 at the first timer.
site,hook,base = 0x44b22e,0x388900,0x38c400
assert site+5+struct.unpack("<i",probe.get(site+1,4))[0] == 0x429c4c
trace = probe.assemble(f"""
    pushfl
    pushal
    cmp $9,%cx
    jne 1f
    mov {base},%esi
    add ${base+4},%esi
    mov (%eax),%eax
    mov %eax,(%esi)
    mov (%edx),%eax
    mov %eax,4(%esi)
    mov (%ebx),%eax
    mov %eax,8(%esi)
    addl $12,{base}
1:  popal
    popfl
    push $0x429c4c
    ret
""")
body += write(hook,trace)+poke(base,0,4)+poke(site+1,(hook-site-5)&0xffffffff,4)
# Record the acting thing and resource at command 108's sound request.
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
ai = 0x580a80 + 9*0x7628
fields = [(0x542530,4),(0x4b274e,6),(0x4b3ae4,4),(0x544098,8),(0x556890,2),
          (ai+0x6c09+64*12,4),(0x544194+8*257,4)]
for id,slot in ((51,82),(41,72),(90,121)):
    t,u = 0x5044a0+124*id,0x4ea7a0+120*slot
    fields += [(t,41),(t+65,6),(u,4),(u+12,108)]
for id in (193,164,176,168,161,163,180,190,174,186,169,173,155,175,182,184):
    t = 0x5044a0+124*id
    fields += [(t,41),(t+59,4)]
for k in (1,9,10):
    p = 0x5440f8 + 257*(k-1)
    fields += [(p+60,88),(p+150,8),(p+169,8),(p+233,6)]
sample = "".join(emit(a,n) for a,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc,output = loaded["install_crc"]()
for at,n in ((ai+9,0x7080),(0x5425b8,0x1a5e),(0x57a990,0x4800),(0x4f1f28,0x12000),
             (loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = sum(n for _,n in fields)+24
body += write(0x38ad00,probe.assemble(sample+"ret\n"))
steps = (1,2,3,5,10,50,100,200,400,600,800,1000,1100,1200,1250,*range(1267,1301),
         1305,1320,1340,1360,1380,1400,1450,1500,1600,1800,2000,2500,3000,4000,5000,
         6000,7000,8000,9000,10000,11000,12000,13000,14000,14900,15000,15352,15353,
         15354,15500,16000,17000,18000,19000,20000)
transfers = (6369,6514,6781,6895,7243,7766,10189,10332,10782,10959,10962,11100,
             11164,11287,11288,11987,12053,12301,12462,12532,13318,13919,14478,
             16282,17110,18345,19320)
steps = sorted(set(steps) | {i+dt for i in transfers for dt in (-1,0,1)})
last = 0
for step in steps:
    body += f"mov ${step-last},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
    if step == 1:
        body += write(site,probe.get(site,5))+emit(base,1536)
    body += f"mov ${sounds},%esi;mov {sounds},%ecx;add $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    body += poke(sounds,0,4)
    body += "mov $0x38ad00,%esi;call *%esi\n"
    last = step
data = o["present"](body,archive,level=level,timeout=2400)
length, = struct.unpack_from("<I",data)
assert 0 < length <= 1532 and length%12 == 0
rects = list(struct.iter_unpack("<6H",data[4:4+length]))
print("// Owner 9 sight at timer 1. Left, top, right, bottom, origin x and y.")
for row in rects:
    print("// " + " ".join(map(str,row)))
data = data[1536:]
total = 0
for step in steps:
    n, = struct.unpack_from("<I",data)
    assert n%8 == 0 and n<1024
    calls,data = data[4:4+n],data[4+n:]
    total += n//8
    assert all(resource==0x800201f0 for _,resource in struct.iter_unpack("<2I",calls))
    sample,data = data[:size],data[size:]
    assert struct.unpack_from("<I",sample)[0] == step
    values = (zlib.crc32(calls),zlib.crc32(sample[:-24]),*struct.unpack_from("<6I",sample,size-24))
    print(f"    {{{step}," + ",".join(map(hex,values)) + "},")
assert not data and total == 29, (len(data),total)
