#!/usr/bin/env python3
"""Generate pause_quit_refs.inc from the Level 1 Quit Game confirmation."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
probe, loaded, poke = (p[k] for k in ("probe","loaded","poke"))
write = loaded["startup"]["poke_bytes"]
back = loaded["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
# At the PostMessageA boundary log the window, message, both parameters,
# flip count and the two live page CRCs. Do not dispatch WM_CLOSE here.
post = probe.assemble("pushal;lea 36(%esp),%esi;mov $16,%ecx;mov $0xe9,%dx;rep outsb;"
                      + emit(loaded["FLIP_COUNT"],4) + pages + "popal;mov $1,%eax;ret $16")
setup = c["setup"] + write(0x388a00,post) + poke(0x620404,0x388a00,4)
setup += poke(0x4c2c20,0x1234,4)
setup += write(0x41468c,probe.get(0x41468c,5))
setup += menu["pointer"](0x200,(300,290)) + menu["pointer"](0x201,(300,290))
setup += menu["pointer"](0x202,(300,290)) + p["menu_tick"]
ranges = c["ranges"] + [(0x4c2c24,1),(0x4c2dae,1),(0x4c2c1c,4)]
sample = "".join(emit(a,n) for a,n in ranges) + p["tail"] + p["frame"]
size = sum(n for _,n in ranges)+8
for x,y in ((280,260),(297,270)):
    body = setup + menu["pointer"](0x200,(x,y)) + p["menu_tick"] + sample
    body += menu["pointer"](0x201,(x,y)) + sample + poke(loaded["FLIP_COUNT"],0,4)
    body += menu["pointer"](0x202,(x,y)) + sample
    data = c["o"]["present"](body,p["archive"],level=p["level"],timeout=30)
    assert len(data)==size*3+28, (len(data),size)
    window,msg,wparam,lparam,flips,front_crc,back_crc = struct.unpack_from("<7I",data,size*2)
    assert (window,msg,wparam,lparam,flips)==(0x1234,16,0,0,2)
    assert front_crc==back_crc==zlib.crc32(bytes(640*480)), (hex(front_crc),hex(back_crc))
    data = data[:size*2] + data[-size:]
    print(f"    {{{x}, {y}, 0x{front_crc:08x}, 0x{back_crc:08x}, {{{{")
    for _ in range(3):
        block,data = data[:size],data[size:]
        rng,pixels = struct.unpack("<II",block[-8:])
        print(f"        {{0x{zlib.crc32(block[:-8]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
    print("    }}},")
