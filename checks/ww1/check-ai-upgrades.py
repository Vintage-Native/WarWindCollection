#!/usr/bin/env python3
"""Level 55 training prerequisites, delayed orders and four-side controls."""
from pathlib import Path
import runpy
import struct
import zlib

here=Path(__file__).resolve().parent
o=runpy.run_path(str(here/"check-command-overlay.py"))
loaded,emit,poke,probe=(o[k] for k in ("loaded","emit","poke","probe"))
call,tick=loaded["call"],loaded["timer_tick"]()
write=loaded["startup"]["poke_bytes"]
sites=(0x499923,0x4999be,0x499a58,0x499af2,0x499b8c)
base=0x38c400
# SI retains the worker from 0x499841. On the last test EDI can
# already hold the player's balance from 0x499b1a.
hook=probe.assemble(f"""
    pushfl
    pushal
    movzwl %si,%edi
    mov {base},%esi
    cmp $0x1c00,%esi
    jae 1f
    add ${base+4},%esi
    mov %edi,(%esi)
    mov %eax,4(%esi)
    mov %edx,8(%esi)
    mov 0x542530,%eax
    mov %eax,12(%esi)
    addl $16,{base}
1:  popal
    popfl
    push $0x48e048
    ret
""")
observe=write(0x388900,hook)+poke(base,0,4)
for site in sites:
    assert site+5+struct.unpack("<i",probe.get(site+1,4))[0]==0x48e048
    observe+=poke(site+1,(0x388900-site-5)&0xffffffff,4)

opening,archive,level,_ = o["camera_setup"](55,(320,240),0)
opening += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
q = 0x5440f8 + 257
requests = 0x587b0a + 2*0x7628
fields = [(0x542530,4),(requests,8),(0x588070+2*0x7628,4),
          (q+42,1),(q+44,8),(q+60,6),(q+96,4),(q+144,8),(q+169,2)]
for id in (8,9,11):
    t,u = 0x5044a0+124*id, 0x4ea7a0+120*id
    fields += [(t,41),(t+65,4),(u,4),(u+12,30),(u+84,5),(u+97,9)]
sample = emit(base,4) + f"mov {base},%ecx;mov ${base+4},%esi;mov $0xe9,%dx;rep outsb\n"
sample += "".join(emit(at,n) for at,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 16 + sum(n for _,n in fields)
body = opening + observe + write(0x38ad00,probe.assemble(sample+"ret\n"))
steps = (1,2,100,200,300,390,*range(394,406),410,420,450,500,600,700,800,900,1000,1200,1500,2000)
last = 0
for step in steps:
    count = step-last-1
    if count:
        body += f"mov ${count},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
    body += poke(base,0,4) + tick + "mov $0x38ad00,%esi;call *%esi\n"
    last = step

# Direct controls at 0x48e048. Restore the live house list on each iteration
# except the last variant, which checks the early return with no houses.
variants = [(1,0,0,f,1) for f in (0,1,2,4,8,16,32,64,128,255)]
variants += [(0,1,1,255,1),(1,1,0,0,1),(1,0,1,0,1),(1,1,1,255,1),(1,1,1,255,0)]
cases = [(side,mask,*v) for side in range(4) for mask in (0,1,2,3,4,8,16,32) for v in variants]
data_at = 0x38c400
body += write(data_at,b"".join(bytes(row) for row in cases))
body += f"""
    movw {q+169},%ax
    movw %ax,0x388e00
    mov ${data_at},%edi
7:  movb (%edi),%al
    movb %al,{q+42}
    movb 2(%edi),%al
    movb %al,{q+63}
    movb 3(%edi),%al
    movb %al,{q+64}
    movb 4(%edi),%al
    movb %al,{q+97}
    movb 5(%edi),%al
    movb %al,{q+145}
    xor %eax,%eax
    cmpb $0,6(%edi)
    je 8f
    movw 0x388e00,%ax
8:  movw %ax,{q+169}
    movl $0x55020001,{requests}
    movl $0xaa010001,{requests+4}
    movzbl 1(%edi),%edx
    mov $2,%eax
    mov $0x48e048,%esi
    call *%esi
    mov $0xe9,%dx
    mov %eax,0x388e04
    mov $0x388e04,%esi
    mov $4,%ecx
    rep outsb
    mov ${requests},%esi
    mov $8,%ecx
    rep outsb
    add $7,%edi
    cmp ${data_at+7*len(cases)},%edi
    jb 7b
"""
data = o["present"](body,archive,level=level,timeout=720)
print("constexpr UpgradeSample upgrade_samples[]{")
for step in steps:
    count, = struct.unpack_from("<I",data)
    calls = list(struct.iter_unpack("<4I",data[4:4+count]))
    block,data = data[4+count:4+count+size],data[4+count+size:]
    assert struct.unpack_from("<I",block)[0] == step and all(row[3] == step for row in calls),(step,calls[:1])
    if step == 397:
        assert calls == [(id,2,mask,397) for id in (8,9,11) for mask in (8,2,4,16)],calls
    call_hash = zlib.crc32(b"".join(struct.pack("<3I",*row[:3]) for row in calls))
    hashes = [call_hash,zlib.crc32(block[:-16]),*struct.unpack_from("<4I",block,size-16)]
    print(f"    {{{step}, " + ", ".join(map(hex,hashes)) + "},")
assert len(data) == len(cases)*12, len(data)
print("};\nconstexpr unsigned upgrade_controls[][8] = {")
for side in range(4):
    values = []
    for mask in range(8):
        chunk,data = data[:12*len(variants)],data[12*len(variants):]
        assert struct.unpack_from("<3I",chunk,len(chunk)-12) == (0,0x55020001,0xaa010001)
        values.append(zlib.crc32(chunk))
    assert len(set(values)) >= 4, (side,values)
    print("    {" + ", ".join(map(hex,values)) + "},")

print("};")
