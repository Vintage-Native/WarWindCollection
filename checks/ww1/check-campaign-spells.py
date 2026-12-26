#!/usr/bin/env python3
"""Use C and a spell shortcut on a caster already present in each campaign."""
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
mouse = loaded["click_message"]
# Level, caster, unit slot, target, selection, key, minimap pan, map release, preparation
cases = [
    (21,7,58,19,228,300,"G",578,230,252,420,0),
    (7,16,28,1,348,324,"M",614,174,276,276,0),
    (14,26,33,274,276,300,"C",616,191,276,276,0),
    (24,2,3,4,228,108,"P",0,0,372,84,0),
    (21,7,58,354,228,300,"G",587,227,252,276,0),
    (7,16,28,24,348,324,"M",0,0,300,276,0),
    (21,7,58,19,228,300,"G",578,230,252,420,1),
    (7,16,28,1,348,324,"M",614,174,276,276,2),
    (7,16,28,36,348,324,"M",0,0,372,348,3),
]

def click(x,y,right=False):
    at = x | (y << 16)
    return mouse(0x200,0,at) + mouse(0x204 if right else 0x201,2 if right else 1,at) + mouse(0x205 if right else 0x202,0,at)

def replay(n):
    mission,actor,slot,target,x,y,key,panx,pany,tx,ty,fixture = cases[n]
    body,archive,level,_ = o["camera_setup"](mission,(320,240),(mission-1)//7)
    body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0) + poke(0x4b33c0,1,1)
    t,u,a = 0x5044a0+actor*124,0x4ea7a0+slot*120,0x5044a0+target*124
    fields = [(0x4b60ec,36),(0x4b6168,12),(0x4b2640,2),(0x4b274c,2),(0x4b264c,1),
              (0x4b271c,12),(0x4da378,368),(0x5440e2,4),(t,41),(u,4),(u+12,108),
              (a,41),(0x4b3ae4,4),(0x4b274e,6)]
    if mission == 14:
        # Opposing units 52 and 54 also cast spells as they walk.
        for enemy,unit in ((52,61),(54,63)):
            fields += [(0x5044a0+124*enemy,41),(0x4ea7a0+120*unit,4),(0x4ea7ac+120*unit,108)]
    fields += [(0x503f28,1400)]
    sample = "pushal\n" + "".join(emit(at,size) for at,size in fields)
    sample += emit(0x542530,4)+"mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    crc,output = loaded["install_crc"]()
    for at,size in ((0x5425b8,0x1a5e),(0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200)):
        sample += f"mov $-1,%eax;mov ${at},%esi;mov ${size},%ecx;mov ${crc},%ebx;call *%ebx\n"+output
    # Preserve priority and insertion order. A covered sprite may not change any pixels.
    sample += """
        mov 0x5425ac,%ebp
        xor %edi,%edi
    1:  cmp 0x5425a0,%edi
        jae 4f
        mov (%ebp,%edi,8),%ebx
    2:  test %ebx,%ebx
        jz 3f
        cmpw $1,4(%ebx)
        jne 5f
        mov $0xe9,%dx
        push %edi
        mov %esp,%esi
        mov $2,%ecx
        rep outsb
        add $4,%esp
        lea 4(%ebx),%esi
        mov $24,%ecx
        rep outsb
    5:  mov (%ebx),%ebx
        jmp 2b
    3:  inc %edi
        jmp 1b
    4:  mov $0xe9,%dx
        mov $255,%al
        out %al,%dx
        out %al,%dx
        popal
        ret
    """
    body += write(0x38ad00,probe.assemble(sample))
    commands = {2:click(x,y),3:mouse(0x100,ord("C"),1),4:mouse(0x100,ord(key),1),6:click(tx,ty)}
    if panx:
        commands[5] = click(panx,pany,True)
    if "--trace-pending" in sys.argv:
        return pending_trace(body,commands,archive,level)
    if fixture == 1:
        # Add three remembered copies of house 352 with distinct subtypes.
        house = 0x5044a0+124*352
        for subtype, col, line in ((24,95,176),(26,99,176),(27,103,176)):
            body += f"""
                pushl {house+4}
                pushl {house}
                pushl {house+79}
            """
            body += poke(house,subtype,1)+poke(house+4,col|(line<<16),4)+poke(house+79,1,2)
            body += call(0x47ba54,352)
            body += f"popl {house+79};popl {house};popl {house+4}\n"
    elif fixture == 2:
        # A destroyed house is rejected by 0x452330.
        body += poke(0x503f28+7+2,0,2)
    elif fixture == 3:
        # Place vehicle 36 at (185,186) via command 101, RET 4.
        body += "push $35897;mov $1,%eax;mov $2,%edx;mov $101,%ebx;xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n"
    steps = [*range(1,21),25,30,40,50,60,70,80,90,100,120,150,200,250,300,400,500,600,700,800,900,1000,1200,1500,2000]
    if fixture:
        steps = steps[:10]
    elif mission == 14:
        steps = sorted(set(steps) | set(range(28,68)))
    elif mission == 21 and target == 19:
        steps = sorted(set(steps) | set(range(294,302)) | {307,308})
    last = 0
    for step in steps:
        body += commands.get(last,"")
        body += f"mov ${step-last},%eax;7:push %eax\n"+tick+"pop %eax;dec %eax;jnz 7b\n"
        body += "mov $0x38ad00,%esi;call *%esi\n"
        last = step
    data = o["present"](body,archive,level=level,timeout=1200)
    size = sum(length for _,length in fields)
    print(f"constexpr CampaignSpell::Frame campaign_spell_{n}[]{{")
    for step in steps:
        row,data = data[:size],data[size:]
        clock,rng,events,ground,cells,pixels = struct.unpack_from("<6I",data)
        assert clock == step, (mission,step,clock)
        data = data[24:]
        end = 0
        while data[end:end+2]!=b"\xff\xff":
            assert end+26 <= len(data)
            end += 26
        sprites,data = data[:end],data[end+2:]
        if n == 0 and step in (297,298):
            # U+18 and the target's effect byte straddle the debit.
            unit_tail = sum(length for _,length in fields[:10])
            victim = unit_tail + 108
            assert (row[unit_tail+6], row[victim+27]) == ((140,0) if step == 297 else (135,4))
        if n == 2 and step in (30,31,41,42):
            hp = struct.unpack_from("<H",row,size-1400+2*7+2)[0]
            assert hp == {30:400,31:47,41:47,42:0}[step]
        print("    {"+str(step)+","+",".join(map(hex,(zlib.crc32(row),rng,events,ground,cells,zlib.crc32(sprites),pixels)))+"},")
    assert not data
    print("};",flush=True)


def pending_trace(body,commands,archive,level):
    # 0x43884a jumps past the frame update when the new route is pending.
    # ESP+0x94 contains the mover ID and 8*EAX the unit slot offset.
    assert probe.get(0x43884a,6) == b"\x0f\x85\xe4\x02\x00\x00"
    body += poke(0x43884c,0x388a00-0x438850,4)
    body += write(0x388a00,probe.assemble("""
        pushfl
        pushal
        movzwl 0xb8(%esp),%edx
        push 0x4ea7c5(,%eax,8)
        push 0x4ea7f4(,%eax,8)
        imul $124,%edx,%ecx
        push 0x5044a8(%ecx)
        push 0x5044a4(%ecx)
        push %edx
        push 0x542530
        mov %esp,%esi
        mov $24,%ecx
        mov $0xe9,%dx
        rep outsb
        add $24,%esp
        popal
        popfl
        push $0x438b34
        ret
    """))
    for i in range(90):
        body += commands.get(i,"") + tick
    data = o["present"](body,archive,level=level,timeout=180)
    rows = list(struct.iter_unpack("<6I",data))
    assert [(timer,id,pos,phase & 65535,goal,flags & 255)
            for timer,id,pos,phase,goal,flags in rows] == [
        (47,52,0xaa0010,2,0xa7001c,0x28),
        (59,52,0xa90012,5,0xa5001e,0x28),
        (65,50,0xa90011,3,0xb40012,0x28)]
    print("PASS WW.EXE deferred spell movement on timers 47, 59 and 65")


if "--trace-pending" in sys.argv:
    replay(2)
else:
    for n in range(len(cases)):
        replay(n)
    print("constexpr CampaignSpell campaign_spells[]{")
    for n,fields in enumerate(cases):
        print("    {"+",".join(map(str,(*fields[:6],ord(fields[6]),*fields[7:])))+f",campaign_spell_{n}}},")
    print("};")
