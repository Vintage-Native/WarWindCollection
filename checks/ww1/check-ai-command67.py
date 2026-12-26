#!/usr/bin/env python3
"""Player 5 tasks 32 through 36 and the first Level 3 command 67."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (o[k] for k in ("loaded","emit","poke","probe"))
opening, archive, level, _ = o["camera_setup"](3,(320,240),0)
write = loaded["startup"]["poke_bytes"]
call, tick = loaded["call"], loaded["timer_tick"]()
# Original 0x41f39b leaves the first redraw pending after mission entry.
opening += call(0x412ea8,0x80010002,0,0,0) + poke(0x4b33c0,1,1)
log = 0x388d00
# Record the task calls, including the earlier construction and training
# on timers 1 and 15. Preserve the return address and stacked cell.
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
for site in (0x475f21,0x475633,0x476b40,0x476391,0x476559,0x47673c,0x476917):
    assert site + 5 + struct.unpack("<i",probe.get(site+1,4))[0] == 0x48a684
    opening += poke(site+1,(0x388900-site-5)&0xffffffff,4)
clear = f"mov ${log},%edi;xor %eax,%eax;mov $5,%ecx;rep stosl\n"
q = 0x5440f8 + 257*4
a = 5*0x7628
actors = [(2,5),(3,6),(4,7),(728,53),(729,54)]
fields = [(0x542530,4),(0x587b0a+a,8),(q+42,1),(q+44,8),(q+123,2),(q+144,16),(q+213,2)]
fields += [(0x587b54+a+11*task,2) for task in range(32,37)]
for id,slot in actors + [(726,51),(732,57)]:
    t, u = 0x5044a0+124*id, 0x4ea7a0+120*slot
    fields += [(t,41),(t+65,4),(u,4),(u+12,30),(u+84,5),(u+97,9)]
sample = emit(log,20) + "".join(emit(at,n) for at,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 36 + sum(n for _,n in fields)


def prepare(task,mode):
    body = f"orb $8,{q+156};movb $1,{q+123};movb $1,{q+124}\n"
    # The class-9 list contains five units on timer 2. At timer 738 only four remain.
    for i,(id,slot) in enumerate(actors):
        t, u = 0x5044a0+124*id, 0x4ea7a0+120*slot
        state = 1 if mode == 5 or (mode == 7 and i < 4) or (mode == 2 and not i) or (mode == 3 and i == 1) else 0
        order = 19 if mode == 3 and not i else 22 if not i else 5
        body += poke(u+21,state,1) + poke(u+97,order,4)
        body += f"andb $251,{u+39};andb $127,{u+37};orb $16,{t+18}\n"
    if mode == 4:
        body += f"andb $127,{0x5044a0+124*2+19}\n"
    if mode == 8:
        body += f"orb $32,{0x5044a0+124*2+18}\n"
    if mode == 6:
        body += f"andb $247,{q+156}\n"
    return body + clear + call(0x474cb4,5,task,0,0)


def capture(task,mode):
    if not task:
        steps = [1,2,15,444,700,*range(730,761),780,800,864,960,1024,1120,1200]
        if mode:
            steps = [1,2,15,100,200,250,300,330,*range(360,391),420,444,700,736,737,738,864,960,1024,1120,1200]
        body, last = opening + (call(0x46c6a4,0,0,0,0) if mode else ''), 0
        for end in steps:
            if end > last + 1:
                body += f"mov ${end-last-1},%eax;7: push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
            body += clear + tick + sample
            last = end
    else:
        steps = [2]
        body = opening + tick*2 + prepare(task,mode) + sample
    data = o["present"](body,archive,level=level,timeout=300)
    assert len(data) == len(steps)*size, (len(data),size)
    for step in steps:
        chunk,data = data[:size],data[size:]
        command = struct.unpack_from("<5I",chunk)
        assert struct.unpack_from("<I",chunk,20)[0] == step
        if not mode and 736 <= step <= 738:
            assert command == (1,2,67,0,0), command
        if not task and mode and step in (373,374,375,390,444):
            assert command == (1,2,67,0,0), command
        if task:
            target = (0,2,3,4,0,0,0,729,2)[mode]
            if mode not in (5,6):
                assert command == ((1,target,67,0,0) if target else (0,)*5),(task,mode,command)
        if command[1]:
            assert command[0] == 1 and command[2] in (15,67,129,135) and not command[3],command
        else:
            assert not any(command)
        seed, maps, cells, frame = struct.unpack_from("<4I",chunk,size-16)
        numbers = [task,mode,step,command[1],command[2],command[4],zlib.crc32(chunk[20:-16]),seed,maps,cells,frame]
        print("    {" + ", ".join(map(str,numbers[:6])) + ", " +
              ", ".join(f"0x{value:08x}" for value in numbers[6:]) + "},",flush=True)


capture(0,0)
for task in range(32,37):
    for mode in range(1,9):
        capture(task,mode)

# Startup applies the speed setting using 0x46c6a4. Check this schedule too.
capture(0,9)
