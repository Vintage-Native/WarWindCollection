#!/usr/bin/env python3
"""Level 20 player 3 training assignments and arrivals."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (o[k] for k in ("loaded","emit","poke","probe"))
opening, archive, level, _ = o["camera_setup"](20,(320,240),2)
write = loaded["startup"]["poke_bytes"]
call, tick = loaded["call"], loaded["timer_tick"]()
# Original 0x41f39b leaves the first redraw pending after mission entry.
opening += call(0x412ea8,0x80010002,0,0,0) + poke(0x4b33c0,1,1)
log = 0x388d00
# Observe the seven training commands at their calls to 0x48a684.
# Keep the register arguments, original return address and stacked cell.
code = probe.assemble(f"""
    pushfl
    pushal
    mov %eax,{log}
    mov %edx,{log+4}
    mov %ebx,{log+8}
    mov %ecx,{log+12}
    mov 40(%esp),%eax
    mov %eax,{log+16}
    popal
    popfl
    push $0x48a684
    ret
""")
opening += write(0x388900,code)
for site in (0x474f46,0x47506f,0x475194,0x4752bd,0x4753e6,0x47550a,0x475633):
    assert site + 5 + struct.unpack("<i",probe.get(site+1,4))[0] == 0x48a684
    opening += poke(site+1,(0x388900-site-5)&0xffffffff,4)
clear = f"mov ${log},%edi;xor %eax,%eax;mov $5,%ecx;rep stosl\n"
q = 0x5440f8 + 257*2
a = 0x587b0a + 0x7628*3
t = 0x5044a0+124*313
actors = [(313,41),(311,39),(301,29),(66,8),(310,38)]
fields = [(0x542530,4), (a,8), (q+42,1), (q+44,8), (q+144,16), (q+177,40)]
fields += [(a+0x4a+11*task,2) for task in range(11,18)]
for id,slot in actors:
    actor, unit = 0x5044a0+124*id, 0x4ea7a0+120*slot
    fields += [(actor,41),(actor+65,4),(unit,4),(unit+12,30),(unit+84,5),(unit+97,9)]
for h in (270,272,278):
    fields += [(0x5044a0+124*h,33)]
sample = emit(log,20) + "".join(emit(at,n) for at,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 36 + sum(n for _,n in fields)
opening += write(0x38c400,probe.assemble(sample+"ret\n"))
record = "mov $0x38c400,%esi;call *%esi\n"


def advance(count):
    if not count:
        return ""
    return f"mov ${count},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"


def capture(case):
    body = opening
    last = 0
    if case == 0:
        steps = [1,2,400,432,433,472,473,474,475,476,480,500,600,700,
                 *range(792,806),854,855,856,900,1000,*range(1058,1066),
                 1100,1200,1400,1600,1800,2000,2201,2279,2500,2885,3000]
    elif case == 1:
        body += call(0x46c6a4,0,0,0,0)
        steps = [1,2,100,200,250,300,314,315,316,400,474,475,500,600,700,800,855,900,1000,1062,1100,1200]
    else:
        body += advance(474)
        last = 474
        if case <= 6:
            # Observe request priority, unavailable funds, an assigned worker
            # and suppression of the command by T+19.
            mask = (0x400,0x400,0x400,0x1000,0x1400)[case-2]
            body += poke(a,mask,4) + poke(a+4,0,4)
            if case == 3:
                body += poke(q+44,0,4)
            if case == 4:
                body += poke(a+0xce,311,2)
            if case == 5:
                body += f"andb $127,{t+19}\n"
            steps = [475,476,477,480]
            if case == 2:
                steps += [500,600,700,800,850,900,950,1000,1100,1200]
        else:
            task = case+4 if case <= 13 else 13
            if case == 14:
                body += poke(0x4ea7a0+120*8+21,0,1) + poke(0x4ea7a0+120*8+97,0,4)
            body += clear + call(0x474cb4,3,task,0,0)
            steps = [474]
    for step in steps:
        if step > last:
            body += advance(step-last-1) + clear + tick
        body += record
        last = step
    data = o["present"](body,archive,level=level,timeout=560)
    assert len(data) == len(steps)*size, (len(data),size)
    for step in steps:
        chunk,data = data[:size],data[size:]
        command = struct.unpack_from("<5I",chunk)
        assert struct.unpack_from("<I",chunk,20)[0] == step
        if case == 0 and step == 475:
            assert command == (1,313,132,0,22290), command
        if case == 0 and step == 855:
            assert command == (1,313,131,0,23292), command
        if case == 1 and step == 315:
            assert command == (1,310,132,0,22290), command
        if case in (2,6) and step == 475:
            assert command == (1,313,130,0,23292), command
        if case in (3,5) and step == 475:
            assert not any(command), command
        if case == 14:
            assert command == (1,66,129,0,24394), command
        if command[1]:
            assert command[0] == 1 and 129 <= command[2] <= 132 and not command[3],command
        else:
            assert not any(command)
        seed, maps, cells, frame = struct.unpack_from("<4I",chunk,size-16)
        numbers = [case,step,command[1],command[2],command[4],zlib.crc32(chunk[20:-16]),seed,maps,cells,frame]
        print("    {" + ", ".join(map(str,numbers[:5])) + ", " +
              ", ".join(f"0x{value:08x}" for value in numbers[5:]) + "},",flush=True)


for case in range(15):
    capture(case)
