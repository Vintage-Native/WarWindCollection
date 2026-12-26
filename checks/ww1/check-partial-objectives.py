#!/usr/bin/env python3
"""Partial campaign objectives at timers 160 and 161."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
r = runpy.run_path(str(here / "check-campaign-results.py"))
o = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, probe, poke, emit, menu = (o[k] for k in ("loaded","probe","poke","emit","menu"))
call = loaded["call"]
tick = loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
fields = [(0x542530,4),(0x4b274e,6),(0x4b26ca,2),(0x544192,2),(0x4b66e8,4),
          (0x4b3ae4,4),(0x544124,8),(0x54418e,4),(0x5441e1,2),(0x544130,2),
          (0x544134,6),(0x544153,1),(0x54415d,1)]
record = "".join(emit(at,n) for at,n in fields)
record += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
for at,n in ((0x57a990,0x4800),(0x4f1f28,0x12000),(loaded["PRESENTED_PIXELS"],307200),
             (menu["PALETTE"],menu["PALETTE_BYTES"])):
    record += f"mov $-1,%eax;mov ${at},%esi;mov ${n},%ecx;mov ${crc},%ebx;call *%ebx\n" + output
size = 20 + sum(n for _,n in fields)

# The outside points and incomplete counts are controls in check-objectives.py.
outside = {4:(163,183),6:(51,183),11:(174,8),12:(16,4),19:(59,36),
           24:(154,176),25:(45,4),26:(162,10),27:(188,189),56:(4,0),
           59:(86,82),61:(71,88),66:(141,62),75:(184,174)}


def capture(index, scenario):
    level = scenario[2]
    _,dead,moves,counts = r["prepare"](scenario)
    if level in outside:
        moves[-1] = (moves[-1][0],*outside[level])
    elif counts:
        counts = (*counts[:2],counts[2]-1,*counts[3:])
    elif level == 16:
        moves.pop()
    elif level not in (17,28):
        assert dead,level
        dead = dead[:-1]
    setup = "".join(call(0x42bfb4,t,0) for t in dead)
    setup += "".join(r["objectives"]["prepare_cell_move"](t,x,y) for t,x,y in moves)
    setup += "".join(poke(0x544134+i,n,1) for i,n in enumerate(counts))
    if level == 8:
        setup += poke(0x544153,2,1) + poke(0x54415d,2,1)
    if level == 17:
        setup += poke(0x544124,9999,4)
    if level == 28:
        for i in range(8):
            setup += f"pushl $1;pushl $0;pushl ${30+i//3};\n" + call(0x42c75c,51,2,0,63+i%3)
    setup += poke(0x542530,159,4)
    body,_,_,_ = o["camera_setup"](level,(320,240),index//10)
    # 0x41ff8f calls 0x41f380. The loaded-movement fixture clears the
    # initial redraw request set by 0x41f39b. Restore it before the poll.
    body += call(0x412ea8,0x80010002,0,0,0) + poke(0x4b33c0,1,1)
    data = loaded["original"](0,render="sequence",variable_pitch=True,ground_click=False,
                              scenario=scenario,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
                              after_presentation=body+r["media"]+setup+(tick+record)*2,
                              extra_stubs=menu["STUBS"],extra_modules=r["archives"])
    assert len(data) == 2*size, (level,len(data))
    def array(values):
        return "{" + ",".join(map(str,values)) + "}"
    frames = []
    for frame in range(2):
        block = data[frame*size:frame*size+size]
        timer,win,loss,ending,phase,leader,mission,events = struct.unpack_from("<I5HII",block)
        assert (timer,win,loss,ending,phase,mission) == (160+frame,0,0,0,0,index%10), (level,block[:22].hex())
        assert leader
        hashes = [zlib.crc32(block[:-20]),*struct.unpack_from("<5I",block,size-20)]
        frames.append(array(map(hex,hashes)))
    print("    " + array([index,level,array(dead),array(array(m) for m in moves),array(counts),array(frames)])+",",flush=True)


scenarios = [s for s in loaded["startup"]["scenarios"](all_campaign=True) if not s[3]]
assert len(scenarios) == 40
# The existing coordinate checks cover the off-map marker separately.
for index,scenario in enumerate(scenarios):
    if scenario[2] != 73:
        capture(index,scenario)
