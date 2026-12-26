#!/usr/bin/env python3
"""Level 75 travel and perimeter orders from F2 mission 9."""
from pathlib import Path
import runpy
import struct
import sys
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,emit,poke,probe = (o[k] for k in ("loaded","emit","poke","probe"))
call,tick = loaded["call"],loaded["timer_tick"]()
write = loaded["startup"]["poke_bytes"]
body,archive,level,_ = o["camera_setup"](75,(156,132),1)
body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)


mouse = loaded["click_message"]
orders = [
    (1,"drag",188,73,253,139),
    (2,"left",608,226),(252,"left",591,229),(602,"left",559,230),
    (1202,"left",549,220),(1432,"left",542,210),(1682,"left",536,200),
    (1922,"left",534,190),(2152,"right",536,186),
    (2153,"left",156,276),(2297,"left",228,276),
]
def control(kind,x,y,x2=0,y2=0):
    if kind == "key":
        return mouse(0x100,x,1)
    pos = x | (y << 16)
    right = kind == "right"
    s = mouse(0x200,0,pos) + mouse(0x204 if right else 0x201,2 if right else 1,pos)
    if kind == "drag":
        pos = x2 | (y2 << 16)
        s += mouse(0x200,1,pos)
    return s + mouse(0x205 if right else 0x202,0,pos)

# 0x42865c to 0x48a684, EAX local, DX actor, BX command, CX target,
# stacked cell, RET 4. Record the perimeter recipients before dispatch.
site,hook,out = 0x42865c,0x388900,0x38cb00
assert site+5+struct.unpack("<i",probe.get(site+1,4))[0] == 0x48a684
tap = probe.assemble(f"""
    pushfl
    pushal
    cmp $137,%bx
    je 1f
    cmp $101,%bx
    jne 2f
1:  mov {out},%edi
    add ${out+4},%edi
    mov 0x542530,%esi
    mov %esi,(%edi)
    mov %eax,4(%edi)
    mov %dx,8(%edi)
    mov %bx,10(%edi)
    mov %cx,12(%edi)
    mov 40(%esp),%ax
    mov %ax,14(%edi)
    addl $16,{out}
2:  popal
    popfl
    push $0x48a684
    ret
""")
body += write(hook,tap)+poke(out,0,4)+poke(site+1,(hook-site-5)&0xffffffff,4)
fields = [(0x4b2640,2),(0x4b264c,1),(0x4b274c,8),(0x4b60ec,6),(0x5440e4,2),(0x4e9828,120)]
for n,slot in ((169,13),(596,137),(597,138),(599,140),(601,142),(612,153),(613,154),(616,157)):
    t,u = 0x5044a0+124*n,0x4ea7a0+120*slot
    fields += [(t,41),(t+65,10),(u,4),(u+12,33),(u+84,22)]
for n in (250,251,255):
    t = 0x5044a0+124*n
    fields += [(t,41),(t+65,10)]
sample = "".join(emit(a,n) for a,n in fields)
sample += "cmpl $0,0x5e0af4;setne %al;mov $0xe9,%dx;out %al,%dx\n"
sample += emit(0x542530,4)+"mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc,output=loaded["install_crc"]()
for a,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(0x5425b8,0x1a5e),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${a},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n"+output
size = sum(n for a,n in fields)+25
body += write(0x38ad00,probe.assemble(sample+"ret\n"))
steps = sorted({1,10,20,50,100,200,500,800,1000,1300,1500,*range(1725,1736),
                1780,1800,1950,1990,2007,2040,2100,2200,2250,*range(2296,2328),2349,
                2400,2450,2500,2600,2700,2800,2900,3000,3200,3400,3600,3800,4000,4200,4800,5600}
               | {at+dt for at,*_ in orders for dt in (0,1,2)})
trace_orders = "--trace-orders" in sys.argv
if trace_orders:
    watcher = runpy.run_path(str(here / "vehicle_order_watch.py"))
    body += watcher["install"](probe)
last = 0
for step in steps:
    for at,*cmd in orders:
        if at==last:
            body+=control(*cmd)
    body+=f"mov ${step-last},%eax;7:push %eax\n"+tick+"pop %eax;dec %eax;jnz 7b\n"
    if not trace_orders:
        body+="mov $0x38ad00,%esi;call *%esi\n"
    last=step
if trace_orders:
    front = loaded["PRESENTED_PIXELS"]
    body += emit(0x542530,4)
    body += f"mov $-1,%eax;mov ${front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n"+output
    data = o["present"](body,archive,level=level,timeout=1200,memory_mb=768)
    rows = watcher["report"](data, steps[-1], 0x59dcb563)
    assert not rows
    sys.exit(0)
body+=emit(out,256)
data=o["present"](body,archive,level=level,timeout=1200)
assert len(data)==size*len(steps)+256, (len(data),len(steps),size)
calls,data = data[-256:],data[:-256]
length, = struct.unpack_from("<I",calls)
assert length == 112
rows=list(struct.iter_unpack("<II4H",calls[4:4+length]))
assert rows == ([(1729,1,n,137,0,2665) for n in (596,597,599,601)] +
                [(2308,1,n,101,0,2281) for n in (612,613,616)])
print("constexpr CampaignInput south75_orders[]{")
for step,kind,*args in orders:
    print(f"    {{{step}, CampaignButton::{kind}, " + ", ".join(map(str,args)) + "},")
print("};")
print("constexpr South75Frame south75_frames[]{")
for t,mode,member,order,target,cell in rows:
    print(f"// Timer {t} mode {mode} actor {member} command {order} target {target} cell {cell}")
for step in steps:
    row,data=data[:size],data[size:]
    timer,*values=struct.unpack_from("<6I",row,size-24)
    assert timer==step
    print(f"    {{{step},"+",".join(map(hex,(zlib.crc32(row[:-24]),*values)))+"},")
assert not data
print("};")
