#!/usr/bin/env python3
"""Generate pause_sound_refs.inc for sound menu control construction and redraw."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
ranges = [(0x4b25a4,4),(0x4b6e84,4),(0x4b76f4,12),(0x4b7708,28),(0x4b7744,4),
          (0x4b33c4,4),(0x5e1d97,1),(0x542530,4),(0x4b264c,1),(0x4b76b0,5)]
back = p["loaded"]["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
sample = "".join(emit(a,n) for a,n in ranges) + """mov 0x4b7700,%esi
    mov $0xe9,%dx
1:  mov $14,%ecx
    rep outsb
    mov (%esi),%esi
    test %esi,%esi
    jnz 1b
""" + p["tail"] + pages
size = sum(n for _,n in ranges) + 12
def original(body):
    return loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
        extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=40)

def controls():
    write = loaded["startup"]["poke_bytes"]
    # Record the EAX music requests at the loaded mission logger boundary.
    music = probe.assemble("pushal;mov 0x388b00,%ecx;mov %eax,0x388b04(,%ecx,4);"
                           "incl 0x388b00;popal;ret")
    body = c["setup"] + menu["bind_archive_module"](3,4)
    body += poke(0x4b76b0,0x3f010101,4) + poke(0x4b76b4,5,1)
    for msg in (0x200,0x201,0x202):
        body += menu["pointer"](msg,(300,170))
    body += p["menu_tick"]*2
    body += write(0x388a00,music) + poke(0x47c854,0xe9,1) + poke(0x47c855,(0x388a00-0x47c859)&0xffffffff,4)
    registry = probe.assemble("pushal;mov 0x388b10,%ecx;mov %eax,0x388b14(,%ecx,8);"
                              "mov %edx,0x388b18(,%ecx,8);incl 0x388b10;popal;ret")
    body += write(0x4789ec,registry)
    events = []
    def event(message,x,y):
        events.append((message,x,y))
        return (poke(0x388b00,0,4) + poke(0x388b10,0,4) + menu["pointer"](0x200,(x,y)) +
                (menu["pointer"](message,(x,y)) if message else p["menu_tick"]) +
                sample + emit(0x388b00,12) + emit(0x388b10,44))
    for x,y,drag in [(280,65,()),(310,65,()),(280,95,()),(180,120,()),(310,95,()),
                     (180,345,()),(340,65,()),(420,95,()),(420,65,()),(340,95,()),
                     (370,65,(300,380,450)),(380,95,(450,381,300)),(280,65,(310,)),
                     (190,380,(320,)),(370,380,(320,)),(190,380,()),
                     (300,170,()),(280,95,()),(370,380,())]:
        body += event(0x201,x,y)
        for at in drag or (x,x):
            body += event(0,at,y)
        end = drag[-1] if drag else x
        body += event(0x202,end,y) + event(0,end,y) + event(0,end,y)
    data = original(body)
    for msg,x,y in events:
        nodes = struct.unpack_from("<I",data,12)[0]
        assert nodes in (9,22)
        length = size + nodes*14 + 12 + 44
        block,data = data[:length],data[length:]
        saved = struct.unpack("<11I",block[-44:])
        assert saved[0] in (0,5)
        if saved[0]:
            assert saved[1::2] == tuple(0x4b14b4 + i*16 for i in range(5))
        values = ", ".join(str(v) for v in saved[2:2*saved[0]+1:2])
        block = block[:-44]
        rng,front,back,count,a,b = struct.unpack("<6I",block[-24:])
        assert count <= 2
        calls = ", ".join(hex(v) for v in (a,b)[:count])
        print(f"    {{0x{msg:x}, {x}, {y}, 0x{zlib.crc32(block[:-24]):08x}, 0x{rng:08x}, "
              f"0x{front:08x}, 0x{back:08x}, {{{calls}}}, {{{values}}}}},")
    assert not data

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--controls",action="store_true",help="generate pause_sound_controls.inc")
if parser.parse_args().controls:
    controls()
    raise SystemExit

for y,settings,track in [(170,0x40400101,5),(170,0x00200001,0),(170,0x3f000100,9),(190,0x40400101,5)]:
    body = c["setup"] + menu["bind_archive_module"](3,4) + poke(0x4b76b0,settings,4) + poke(0x4b76b4,track,1)
    body += menu["pointer"](0x200,(300,170))
    body += menu["pointer"](0x201,(300,170)) + sample
    body += menu["pointer"](0x200,(300,y)) + menu["pointer"](0x202,(300,y)) + sample
    body += (p["menu_tick"] + sample)*3
    data = original(body)
    print(f"    {{{y}, 0x{settings:08x}, {track}, {{{{")
    for count in (9,) + (22 if y == 170 else 9,)*4:
        length = size + count * 14
        block,data = data[:length],data[length:]
        assert struct.unpack_from("<I",block,12)[0] == count
        rng,front_crc,back_crc = struct.unpack("<III",block[-12:])
        print(f"        {{0x{zlib.crc32(block[:-12]):08x}, 0x{rng:08x}, 0x{front_crc:08x}, 0x{back_crc:08x}}},")
    assert not data
    print("    }}},",flush=True)
