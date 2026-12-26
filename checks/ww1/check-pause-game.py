#!/usr/bin/env python3
"""Generate pause_game_refs.inc through Level 1 Q, Change Game Options and return."""
from pathlib import Path
import runpy
import sys
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
write = loaded["startup"]["poke_bytes"]
body = c["setup"] + menu["bind_archive_module"](3,4)
body += poke(0x4b76b5,0x01030201,4)+poke(0x4b76b9,0x0100,2)
# The opening cinematic left flags 0x140 before Level 1.
body += poke(0x5e1da0,0x140,4)
body += poke(0x388b00,7,4)
body += write(0x478a6c,probe.assemble("incl 0x388b04;mov 0x388b00,%eax;ret"))
body += write(0x4789ec,probe.assemble("""
    pushal
    mov 0x388b08,%ecx
    mov %eax,0x388b10(,%ecx,8)
    mov %edx,0x388b14(,%ecx,8)
    incl 0x388b08
    cmp $0x4b1fe8,%eax
    jne 1f
    mov %edx,0x388b00
1:  popal
    ret
"""))
ranges = [(0x4b25a4,4),(0x4b6e84,4),(0x4b76f4,12),(0x4b7708,28),(0x4b33c4,4),
          (0x5e1d96,2),(0x542530,4),(0x4b76b5,6),(0x4ba514,4),(0x4b26a0,40),(0x5e1da0,4)]
back = loaded["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
sample = "".join(emit(a,n) for a,n in ranges) + """mov 0x4b7700,%esi
    mov $0xe9,%dx
1:  mov $14,%ecx
    rep outsb
    mov (%esi),%esi
    test %esi,%esi
    jnz 1b
""" + p["tail"] + pages + emit(0x388b04,8) + emit(0x388b10,48)
events = []
def event(msg,x,y):
    global body
    events.append((msg,x,y))
    body += poke(0x388b04,0,4)+poke(0x388b08,0,4)+menu["pointer"](0x200,(x,y))
    # Exercise the audio-present subtitle branch separately from button playback.
    audio = msg == 0x202 and (x,y) == (375,195) and len(events) > 90
    if audio: body += poke(0x4b2600,1,4)
    body += (menu["pointer"](msg,(x,y)) if msg else p["menu_tick"]) + sample
    if audio: body += poke(0x4b2600,0,4)

for x,y,hold in [(300,190,()),(330,99,()),(410,99,(410,)*6),(330,130,(330,)),(410,130,()),
                 (330,160,()),(410,160,(410,)*5),(355,99,(300,355,440)),(365,130,(440,300,365)),
                 (375,160,(375,440,300)),(375,195,()),(410,195,()),(410,227,()),(375,227,()),
                 (410,259,()),(375,259,()),(410,291,()),(375,291,()),(210,360,()),
                 (300,190,()),(375,195,()),(375,160,(380,)),(410,227,()),(390,360,())]:
    event(0x201,x,y)
    for held in hold: event(0,held,y)
    event(0x202,x,y)
    event(0,x,y)
    event(0,x,y)
resume = "--resume" in sys.argv
if resume:
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(300,270))
    # Reproduce stationary pursuit with no movement or event zero.
    t,u = 0x50451c,0x4ea818
    body += poke(u+21,1,1)+poke(u+2,2,2)+poke(t+124+24,3,1)
    body += poke(t+20,2,1)+poke(t+37,1,1)+poke(t+8,0,1)
    # Emulate same-surface DirectDraw BltFast with overlap-safe copies.
    # Forward all other calls to the existing surface implementation.
    vtable = loaded["FRAME_SCREEN"] + 0x100
    body += f"mov {vtable+0x1c},%eax;mov %eax,0x388b80\n"
    body += poke(vtable+0x1c,0x388c00,4) + write(0x388c00,probe.assemble("""
        mov 4(%esp),%eax
        cmp 16(%esp),%eax
        je 1f
        jmp *0x388b80
    1:  pushal
        mov 8(%eax),%edx
        mov 4(%eax),%edi
        mov %edi,%esi
        mov 44(%esp),%ebp
        imul %edx,%ebp
        add 40(%esp),%edi
        add %ebp,%edi
        mov 52(%esp),%ebp
        mov 4(%ebp),%eax
        imul %edx,%eax
        add (%ebp),%esi
        add %eax,%esi
        mov 8(%ebp),%ebx
        sub (%ebp),%ebx
        mov 12(%ebp),%eax
        sub 4(%ebp),%eax
        cmp %esi,%edi
        jb 2f
        mov %eax,%ecx
        dec %ecx
        imul %edx,%ecx
        lea -1(%ecx,%ebx),%ecx
        add %ecx,%edi
        add %ecx,%esi
        sub %ebx,%edx
        neg %edx
        std
        jmp 3f
    2:  sub %ebx,%edx
    3:  mov %ebx,%ecx
        rep movsb
        add %edx,%esi
        add %edx,%edi
        dec %eax
        jnz 3b
        cld
        popal
        xor %eax,%eax
        ret $24
    """))
    body += emit(0x4b6e94,4)
    moves = [(300,240,0),(639,479,0),(0,0,0),(300,240,0x25),(300,240,0x26),
             (300,240,0x27),(300,240,0x28),(300,240,0)]
    for x,y,key in moves:
        body += menu["pointer"](0x200,(x,y))
        if key: body += p["key"](0x100,key,1)
        body += p["tick"] + emit(0x5440e2,4)+emit(0x4b272a,4)+emit(0x4b76b5,6)+emit(t+37,1)+emit(u+21,1)+pages
data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
    ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
    after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
    extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=90)
for i,(msg,x,y) in enumerate(events):
    count, = struct.unpack_from("<I",data,12)
    n = sum(n for _,n in ranges) + count*14
    rng,front,back,reads,writes = struct.unpack_from("<5I",data,n)
    assert count in (9,19) and writes <= 6, (i,count,writes)
    saved = ", ".join(hex(v) for v in struct.unpack_from(f"<{2*writes}I",data,n+20))
    if not resume: print(f"    {{{msg:#x}, {x}, {y}, {reads}, {{{saved}}}, 0x{zlib.crc32(data[:n]):08x}, 0x{rng:08x}, 0x{front:08x}, 0x{back:08x}}},")
    data = data[n+68:]
if resume:
    assert data[:4] == bytes(4)
    data = data[4:]
    for x,y,key in moves:
        front,back = struct.unpack_from("<II",data,16)
        print(f"    {{{x}, {y}, {key}, 0x{zlib.crc32(data[:16]):08x}, 0x{front:08x}, 0x{back:08x}}},")
        data = data[24:]
assert not data
