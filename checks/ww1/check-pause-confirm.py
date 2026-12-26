#!/usr/bin/env python3
"""Generate pause_confirm_refs.inc for the three Level 1 pause confirmations."""
from pathlib import Path
import runpy
import struct
import zlib

p = runpy.run_path(str(Path(__file__).with_name("check-pause-menu.py")))
o, menu, key, emit = (p[k] for k in ("o", "menu", "key", "emit"))
setup = p["palette"] + p["setup"] + f"orb $1,{p['t']+16}\n"
setup += p["tick"] + key(0x100,ord("Q"),1) + p["tick"] + p["menu_tick"]*2
ranges = [(0x4b25a4,4),(0x4b6e84,8),(0x4b76f4,12),(0x4b7708,4),(0x4b7744,4),
          (0x4b33c4,4),(0x5e1d10,104),(0x5e1d94,4),(0x542530,4),(0x4b264c,1)]
sample = "".join(emit(a,n) for a,n in ranges) + p["tail"] + p["frame"]
size = sum(n for _,n in ranges) + 8

def click(x,y):
    return menu["pointer"](0x201,(x,y)) + sample + menu["pointer"](0x202,(x,y)) + sample

if __name__ == "__main__":
    for action,y in [(7,250),(15,290),(16,210)]:
        body = setup + menu["pointer"](0x200,(300,y)) + click(300,y)
        for pos in ((300,y),(265,250),(297,270),(298,270),(349,250),(350,250),(374,270)):
            body += menu["pointer"](0x200,pos) + p["menu_tick"] + sample
        # Release after a move without another timer. The cached choice still wins.
        end = (375,270) if action == 16 else (374,270)
        body += menu["pointer"](0x201,(374,270)) + sample
        body += menu["pointer"](0x200,end) + menu["pointer"](0x202,end) + sample
        body += (p["menu_tick"] + sample)*2
        data = o["present"](body,p["archive"],level=p["level"])
        assert len(data) == size*13
        print(f"    {{{action}, {y}, {{{{")
        for step in range(13):
            block,data = data[:size],data[size:]
            active, = struct.unpack_from("<I",block,28)
            assert active == (1 <= step < 10), (step,active)
            rng,pixels = struct.unpack("<II",block[-8:])
            print(f"        {{0x{zlib.crc32(block[:-8]):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
        print("    }}},")
