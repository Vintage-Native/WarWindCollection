#!/usr/bin/env python3
"""Player orders in Level 22, a briefing save round trip and Level 23."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--compare-save", type=Path, help="compare all bytes with a port briefing save")
parser.add_argument("--vehicle", action="store_true", help="replay the Level 23 vehicle inputs instead of the idle opening")
parser.add_argument("--trace-orders", action="store_true", help="record vehicle order writes during --vehicle")
options = parser.parse_args()
if options.trace_orders and not options.vehicle:
    parser.error("--trace-orders requires --vehicle")
here = Path(__file__).resolve().parent
results = runpy.run_path(str(here / "check-campaign-results.py"))
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded,menu,emit,poke,probe = (o[k] for k in ("loaded","menu","emit","poke","probe"))
call,tick,mouse = loaded["call"],loaded["timer_tick"](),loaded["click_message"]
write = loaded["startup"]["poke_bytes"]

# Completed timer, control, client coordinates. The second click of each
# minimap pair uses the right button to follow the selected group.
orders = [
    (3,"drag",250,224,390,285),
    (4,"left",577,179),(5,"right",577,179),
    (980,"left",577,166),(981,"right",577,166),
    (1390,"left",617,170),(1391,"right",617,170),
    (1980,"left",252,252),(1981,"key",ord("Y"),0),
    (1982,"drag",180,172,310,320),
    (1983,"left",617,183),(1984,"right",617,183),
    (2300,"left",549,198),(2301,"right",549,198),
    (3050,"left",534,202),(3051,"right",534,202),
    (3340,"left",535,193),(3341,"right",535,193),
    (3550,"key",ord("A"),0),(3551,"left",252,348)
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


body,_,scenario,_ = o["camera_setup"](22,(156,132),3)
# The initialized speed is 3. Supply the lowest opponent difficulty
# before the campaign loader runs. There are no changes to game records.
scenario = (*scenario[:4],[*scenario[4],(0x4b76b6,0,1)],*scenario[5:])
body += call(0x412ea8,0x80010002,0,0,0) + call(0x46c6a4,0,0,0,0)
body += poke(0x4b33c0,1,1) + results["media"]
# Supply the names chosen by F4 in the startup logger, as in 0x46889b.
names = results["archives"][0].read_bytes()
body += poke(menu["PICK"],3,4) + poke(menu["MOVIE_TRACE"],0,4)
body += write(0x54410d,menu["resource_string"](names,0x43c)+b"\0")
actors = ((2,1),(3,2),(4,3),(5,4),(84,81),(6,5),(8,6),(10,7),(11,8),(12,9),(13,10),(80,77))
fields = [(0x542530,4),(0x4b274e,6),(0x4b26ca,2),(0x544192,2),(0x4b66e8,4),
          (0x4b3ae4,4),(0x4b76b5,2),(0x544124,24),(0x54418e,8),(0x5441e1,2),
          (0x5440e2,4),(0x4b2640,2),(0x4b274c,2),(0x4b60ec,6)]
for id,slot in actors:
    t,u = 0x5044a0 + 124*id,0x4ea7a0 + 120*slot
    fields += [(t,41),(t+65,6),(u,4),(u+12,32),(u+84,5),(u+97,9)]
sample = "".join(emit(at,n) for at,n in fields)
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
crc, output = loaded["install_crc"]()
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200),
             (menu["PALETTE"],menu["PALETTE_BYTES"])):
    sample += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 20 + sum(n for _,n in fields)
body += write(0x38ad00,probe.assemble(sample+"ret\n"))
actions = {step:control(*args) for step,*args in orders}
steps = {1,2,3,6,7,10,50,100,180,240,300,410,570,680,840,1040,1050,*range(1052,1069),
         1080,1100,1150,1200,1250,1300,1350,1500,1600,1700,1820,2000,2050,2100,2150,
         2200,2270,2350,2400,2500,2600,2750,2900,3000,3100,3190,3240,3300,3440,
         3600,3650,3700,3770,3839,3840,3900,3950,3990,3999,4000,4001}
for t in actions:
    steps.update((t,t+1,t+2))
last = 0
for step in sorted(steps):
    body += actions.get(last,"")
    count = step-last
    body += f"mov ${count},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
    body += "mov $0x38ad00,%esi;call *%esi\n"
    last = step
movie = menu["MOVIE_TRACE"]
probe.put(menu["MOVIE_HOOK"],probe.assemble(f"""
    pushal
    incl {movie}
    movl %edx,{movie+4}
    movl %eax,%esi
    movl ${movie+8},%edi
1:  lodsb
    stosb
    testb %al,%al
    jne 1b
    popal
    xor %eax,%eax
    ret
"""))
probe.jump(0x411d38,menu["MOVIE_HOOK"])
body += poke(0x4c2c25,280 | (240 << 16),4)+menu["message"](0x100,13,1)+menu["pointer"](0x201,(280,240))
body += emit(0x4b26ca,2)+emit(movie,4)+menu["pointer"](0x202,(280,240))
body += emit(movie,40)+emit(0x4b25a4,4)
# Reserve a handle in the probe's fixed CRT table for the next scenario.
body += """
    movl 0x61de1c,%ecx
    movl 0x61de20,%esi
    movl $0x389000,%edi
    rep movsl
    movl $0,(%edi)
    movl $0x389000,0x61de20
    incl 0x61de1c
"""
def checksum(addr,length):
    return f"mov $-1,%eax;mov ${addr},%esi;mov ${length},%ecx;mov ${crc},%ebx;call *%ebx\n" + output

brief_fields = [(0x4b6f1c,1),(0x4b74cc,4),(0x5e1d00,2),(0x4b6f14,8),(0x4b6f20,68),
                (0x5e18a0,248),(0x5e14e0,240),(0x5440f8,42),(0x4b66e8,4),(0x4b6e84,4)]
brief = "".join(emit(a,n) for a,n in brief_fields)
brief += checksum(loaded["PRESENTED_PIXELS"],307200) + checksum(menu["PALETTE"],menu["PALETTE_BYTES"])
brief_size = sum(n for _,n in brief_fields)+8
body += write(0x38b200,probe.assemble(brief+"ret\n"))
advance = (510,420)
positions = [(520,350),(580,380),(520,350),(580,355),advance,advance,(30,400),advance,advance,(297,270)]
files = runpy.run_path(str(here / "save-stream.py"))["STUBS"]
for i,pos in enumerate([None,*positions]):
    if i==2:
        body += """
            mov $0x100000,%eax
            mov $0x49a397,%edx
            call *%edx
            mov %eax,0x388b04
            mov %eax,0x388b08
            mov %eax,0x388b0c
            add $0x100000,%eax
            mov %eax,0x388b10
        """
        for j,(a,asm) in enumerate(files.items()):
            code = probe.assemble(asm)
            body += f"mov ${a},%esi;mov ${0x389800+128*j},%edi;mov ${len(code)},%ecx;rep movsb\n"
            body += write(a,code)
    if i==5:
        for j,(a,asm) in enumerate(files.items()):
            body += f"mov ${0x389800+128*j},%esi;mov ${a},%edi;mov ${len(probe.assemble(asm))},%ecx;rep movsb\n"
    if pos:
        events = (0x200,0x201,0x202) if i<len(positions) else (0x200,)
        body += "".join(menu["pointer"](event,pos) for event in events)
    body += menu["tick"](menu["BRIEFING"],320160+80*i) + "mov $0x38b200,%esi;call *%esi\n"
body += emit(0x388b04,12) + """
    mov 0x388b04,%esi
    mov 0x388b08,%ecx
    sub %esi,%ecx
    mov $0xe9,%dx
    rep outsb
"""
body += poke(0x4c29ec,321040,4) + menu["pointer"](0x201,pos) + menu["pointer"](0x202,pos)
body += emit(movie,40) + emit(0x4b25a4,4) + emit(0x4b6e84,4) + emit(0x542530,4)
body += emit(0x4d5b78,0x4800)+emit(0x4f1f28,0x12000)
body += emit(0x5044a0,124*2048) + emit(0x4ea7a0,120*255)

# Each unit's group list contains a dword ID followed by a next link.
# Emit the IDs including their order. The two programs allocate separately.
body += """
    push %ebp
    mov $0x5044a0,%ebp
1:  cmpb $2,1(%ebp)
    jne 4f
    mov 49(%ebp),%ebx
2:  test %ebx,%ebx
    jz 3f
    mov %ebx,%esi
    mov $4,%ecx
    mov $0xe9,%dx
    rep outsb
    mov 4(%ebx),%ebx
    jmp 2b
3:  push $0xffffffff
    mov %esp,%esi
    mov $4,%ecx
    mov $0xe9,%dx
    rep outsb
    pop %eax
4:  add $124,%ebp
    cmp $0x5424a0,%ebp
    jb 1b
    pop %ebp
"""
body += poke(0x4b2648,0,4) + write(0x41af08,probe.get(0x41af08,5))
if options.vehicle:
    vehicle = runpy.run_path(str(here / "level23_vehicle.py"))
    program, world_steps, stride = vehicle["scenario"](
        emit, loaded, checksum, probe, write, mouse, control, tick, menu, trace_orders=options.trace_orders)
    if options.trace_orders:
        watcher = runpy.run_path(str(here / "vehicle_order_watch.py"))
        body += watcher["install"](probe)
        program += emit(0x542530,4) + checksum(loaded["PRESENTED_PIXELS"],307200)
    body += program
else:
    world = emit(0x542530,4)+"mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    world_fields = ((0x5044a0+124,124*3),(0x4ea7a0+120,120*3),(0x57a990,0x4800),
                    (0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200),
                    (menu["PALETTE"],menu["PALETTE_BYTES"]),(0x5425b8,0x1a5e),(0x544098,8),
                    (0x4b3ae4,4),(0x54403d,1))
    for a,n in world_fields:
        world += checksum(a,n)
    body += write(0x38b600,probe.assemble(world+"ret\n"))
    world_steps = [1,2,3,4,5,10,20,40,60,80,100,120,140,159,160,161,180,200,240,300,320,350,400,500]
    last = 0
    for step in world_steps:
        body += f"mov ${step-last},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n"
        body += "mov $0x38b600,%esi;call *%esi\n"
        last = step

data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=scenario,
                          ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
                          after_presentation=body,extra_modules=results["archives"],
                          memory_mb=768 if options.trace_orders else 0,
                          extra_stubs={**menu["STUBS"],**results["objectives"]["registry_stubs"](),
                                       "DeleteObject":"mov $1,%eax;ret $4","SetThreadPriority":"mov $1,%eax;ret $8",
                                       "CreateThread":"mov $1,%eax;ret $24",
                                       "MapVirtualKeyA":runpy.run_path(str(here / "check-input.py"))["MAP_VIRTUAL_KEY"],
                                       "DefWindowProcA":"xor %eax,%eax;ret $16"},timeout=3600 if options.vehicle else 1200)

def reference(line):
    if not options.vehicle:
        print(line)


reference("constexpr CampaignInput level22_inputs[]{")
for step,kind,*args in orders:
    reference(f"    {{{step},CampaignButton::{kind}," + ",".join(map(str,args)) + "},")
reference("};\nconstexpr CampaignFrame level22_frames[]{")
for step in sorted(steps):
    block,data = data[:size],data[size:]
    timer,win,loss,ending,phase,leader,mission,events = struct.unpack_from("<I5HII",block)
    assert (timer,win,loss,ending,phase) == (min(4000,step),int(step>=4000),0,0,int(step>=4000)), (step,block[:24].hex())
    assert leader == 2 and mission == 0 and block[22:24] == bytes((3,0))
    values = [zlib.crc32(block[:-20]),*struct.unpack_from("<5I",block,size-20)]
    reference(f"    {{{step}," + ",".join(hex(i) for i in values) + "},")
reference("};")

assert struct.unpack_from("<HIII32sI",data) == (1,0,1,320,b"VIDS\\SH\\SH1CH.AVI".ljust(32,b"\0"),menu["BRIEFING"])
data = data[50:]
reference("constexpr Briefing22 level22_briefing[]{")
for i,(x,y) in enumerate([(0,0),*positions]):
    frame,data = data[:brief_size],data[brief_size:]
    if i <= 4:
        assert struct.unpack_from("<I4xII",frame,7) == [(3,0,0),(4,1,0),(4,1,0),(0,1,1),(4,1,0)][i]
    state = zlib.crc32(frame[:-8])
    pixels,palette = struct.unpack_from("<II",frame,brief_size-8)
    reference(f"    {{{x},{y},{state:#x},{pixels:#x},{palette:#x}}},")
reference("};")
start,end,read = struct.unpack_from("<3I",data)
assert read == end and end-start == 879169
file,data = data[12:12+end-start],data[12+end-start:]
if options.compare_save:
    assert file == options.compare_save.read_bytes(), "briefing save differs"
reference(f"constexpr unsigned level22_save_size = {len(file)}, level22_save_crc = {zlib.crc32(file):#x};")
assert struct.unpack_from("<II32sIII",data) == (2,320,b"VIDS\\SH\\SH2MS.AVI".ljust(32,b"\0"),0x41fd58,5,0)
data = data[52:]
ground,data = data[:0x4800],data[0x4800:]
cells,data = data[:0x12000],data[0x12000:]
things,data = bytearray(data[:124*2048]),data[124*2048:]
units,data = data[:120*255],data[120*255:]
assert struct.unpack_from("<BBHHH",things,3*124) == (43,2,3,6,7) and units[120*3+83] == 1
groups = bytearray()
for at in range(0,len(things),124):
    if things[at+1] != 2:
        continue
    # Replace just the list pointer. Compare every group member below.
    has_group = any(things[at+49:at+53])
    things[at+49:at+53] = bytes(4)
    assert has_group == (data[:4] != b"\xff"*4)
    while True:
        node,data = data[:4],data[4:]
        groups.extend(node)
        if node == b"\xff"*4:
            break
        assert 0 < int.from_bytes(node,"little") < 2048
startup = (ground,cells,things,units,groups)
reference("constexpr unsigned level23_start[]{" + ",".join(hex(zlib.crc32(v)) for v in startup) + "};")
if options.trace_orders:
    rows = watcher["report"](data, world_steps[-1], 0xbbfa21f0)
    # Slot 1 is cleared 52 times. Each is followed by a word store at
    # +30. Vessel 33 in slot 3 only receives a destination row.
    assert len(rows) == 105 and zlib.crc32(data[:-8]) == 0x77ef217e
    for first, second in zip(rows[:-1:2], rows[1::2]):
        assert first[1:] == (0x45a883,0x4e9848,0)
        assert second == (first[0],0x45a897,0x4e9846,0)
    assert rows[-1] == (30251,0x48d7a0,0x4e9896,0)
elif options.vehicle:
    vehicle["report"](data, world_steps, stride)
else:
    print("constexpr unsigned level23_world[][12]{")
    for step in world_steps:
        row = struct.unpack_from("<12I",data)
        data = data[48:]
        assert row[0] == step
        print(f"    {{{step}," + ",".join(map(hex,row[1:])) + "},")
    assert not data
    print("};")
