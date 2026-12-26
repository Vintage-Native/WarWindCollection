#!/usr/bin/env python3
"""Generate pause_goal_refs.inc for Review Scenario Goal and dismissal."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-confirm.py")))
p, menu, emit = (c[k] for k in ("p","menu","emit"))
ranges = [(0x4b25a4,4),(0x4b6e84,4),(0x4b76f4,12),(0x4b7708,28),(0x4b7744,4),
          (0x4b33c4,4),(0x5e1d97,1),(0x542530,4),(0x4b264c,1)]
back = p["loaded"]["FRAME_SCREEN"] + 0xc04
pages = p["frame"] + p["frame"].replace(f"mov {p['front']},%esi", f"mov {back},%esi")
sample = "".join(emit(a,n) for a,n in ranges) + p["tail"] + pages
size = sum(n for _,n in ranges) + 12
for side,mission,x,y in [(0,0,0,0),(0,0,300,270),(0,1,100,100),(2,0,0,0),(3,9,300,230)]:
    body = c["setup"] + menu["pointer"](0x200,(300,230))
    body += menu["pointer"](0x201,(300,230)) + sample + menu["pointer"](0x202,(300,230)) + sample
    # Vary the resource selectors after opening the panel on the same Level 1 pages.
    body += p["poke"](0x4b342e,side,1) + p["poke"](0x4b66e8,mission,4)
    body += (p["menu_tick"] + sample)*3
    if x:
        body += menu["pointer"](0x200,(x,y)) + menu["pointer"](0x201,(x,y)) + sample
        body += menu["pointer"](0x202,(x,y)) + sample
    else:
        body += p["key"](0x100,32,1) + sample + p["key"](0x100,13,1) + sample
    body += (p["menu_tick"] + sample)*3
    data = c["o"]["present"](body,p["archive"],level=p["level"])
    assert len(data)==size*10
    print(f"    {{{side}, {mission}, {x}, {y}, {{{{")
    for step in range(10):
        block,data = data[:size],data[size:]
        assert struct.unpack_from("<I",block,20)[0] == (5 if 1 <= step < 6 else 0)
        rng,front_crc,back_crc = struct.unpack("<III",block[-12:])
        print(f"        {{0x{zlib.crc32(block[:-12]):08x}, 0x{rng:08x}, 0x{front_crc:08x}, 0x{back_crc:08x}}},")
    print("    }}},",flush=True)
