#!/usr/bin/env python3
"""Generate pause_return_refs.inc for Level 1 Return to Main Menu."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
write = loaded["startup"]["poke_bytes"]
setup = p["palette"] + p["setup"] + menu["bind_archive_module"](3,4)
setup += write(0x41468c,probe.get(0x41468c,5))
setup += f"orb $1,{p['t']+16}\n"
# Record the four EAX requests at the loaded mission logger's music boundary.
music = probe.assemble("pushal;push %eax;mov %esp,%esi;mov $4,%ecx;mov $0xe9,%dx;"
                       "rep outsb;pop %eax;popal;ret")
record = write(0x388a00,music) + poke(0x47c854,0xe9,1) + poke(0x47c855,(0x388a00-0x47c859)&0xffffffff,4)
ranges = c["ranges"] + [(0x4b7704,4),(0x4b6e98,13),(0x4b2744,4),(0x4b274c,2),
                        (0x4b60ee,2),(0x4b6168,2),(0x4b26ca,2),(0x4b3ae4,4),
                        (0x4b271c,12),(0x544016,90),(0x4c2c24,1),(0x4c2d57,1),
                        (0x5e1dc0,4),(0x5425b8,0x1a5e),(0x5e0ae0,200)]
ai = (f"mov $-1,%eax;mov $0x580a80,%esi;mov ${13*0x7628},%ecx;"
      f"mov ${p['crc']},%ebx;call *%ebx;\n") + p["output"]
sample = "".join(emit(a,n) for a,n in ranges) + ai + p["tail"] + p["frame"] + emit(0x4c2140,1024)
size = sum(n for _,n in ranges)+1036
for delay in (1,10):
    body = setup + p["tick"]*delay + p["key"](0x100,ord("Q"),1) + p["tick"] + p["menu_tick"]*2
    body += menu["pointer"](0x200,(300,250)) + menu["pointer"](0x201,(300,250)) + menu["pointer"](0x202,(300,250))
    body += p["menu_tick"] + menu["pointer"](0x200,(280,260)) + p["menu_tick"]
    body += menu["pointer"](0x201,(280,260)) + record + menu["pointer"](0x202,(280,260)) + sample
    now = (delay+5)*80
    for delta in (20,60,100):
        body += menu["tick"](0x468bf0, now+delta) + sample
    data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
        extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=40)
    assert len(data)==16+4*size, len(data)
    assert struct.unpack_from("<4I",data)==(0xffffffff,1,0xffffffff,10)
    data = data[16:]
    print(f"    {{{delay}, {{{{")
    for step in range(4):
        block,data = data[:size],data[size:]
        rng,pixels = struct.unpack("<II",block[-1032:-1024])
        print(f"        {{0x{zlib.crc32(block[:-1032]):08x}, 0x{rng:08x}, 0x{pixels:08x}, 0x{zlib.crc32(block[-1024:]):08x}}},")
    print("    }}},")
