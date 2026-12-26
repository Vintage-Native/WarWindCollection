#!/usr/bin/env python3
"""Generate loop_effects_refs.inc from the Level 1 unit subtype."""
from pathlib import Path
import runpy
import struct
import zlib

c = runpy.run_path(str(Path(__file__).with_name("check-pause-preview.py")))
p, probe, loaded, menu, poke, emit, method = (c[k] for k in ("p","probe","loaded","menu","poke","emit","method"))
body = p["palette"] + p["setup"] + menu["bind_archive_module"](3,4) + menu["bind_archive_module"](4,2)
body += c["device_setup"] + f"orb $1,{p['t']+16}\n"
body += method(0x48,1,"mov 0x4c2c1c,%eax","mov $-6,%eax")
body += method(0x24,2,"mov 0x388be8,%eax","mov 0x388be8,%eax;mov %eax,(%esi);mov $-7,%eax")
for addr in (0x388bf4,0x388be4,0x388bf8):
    body += poke(addr,0,4)
steps = [(1,0),(1,5),(0,5),(0,0),(1,0)]
for index,(request,flags) in enumerate(steps):
    if index == 4: body += poke(0x4b76b0,0,1)
    body += poke(0x5044a0 + 124*2,5 if request else 18,1)
    body += poke(0x388be8,flags,4) + poke(0x388c00,0,4) + p["tick"]
    body += emit(0x388c00,4) + "mov 0x388c00,%ecx;mov $0x388c04,%esi;mov $0xe9,%dx;rep outsb\n"
    body += emit(0x4c2960,136) + emit(0x4c2c1c,4) + emit(0x5e1db0,4) + p["frame"]
data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
    ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
    after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004",probe.app/"Data"/"RES.002"),
    extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=40)
for _ in steps:
    size, = struct.unpack_from("<I",data)
    calls = list(struct.iter_unpack("<IIi",data[4:4+size]))
    data = data[4+size:]
    hr,mask,frame = struct.unpack_from("<iII",data,136)
    events = ", ".join(f"{{0x{t:x}, 0x{obj:x}, {arg}}}" for t,obj,arg in calls)
    print(f"    {{{{{events}}}, 0x{zlib.crc32(data[:136]):08x}, {hr}, 0x{mask:x}, 0x{frame:08x}}},")
    data = data[148:]
assert not data
