#!/usr/bin/env python3
"""Generate stop_effects_refs.inc from two Level 1 timers and the result screen."""
from pathlib import Path
import runpy
import struct
import zlib

p = runpy.run_path(str(Path(__file__).with_name("check-pause-menu.py")))
probe, loaded, menu, poke, emit = (p[k] for k in ("probe","loaded","menu","poke","emit"))
write = loaded["startup"]["poke_bytes"]
setup = p["palette"] + p["setup"] + menu["bind_archive_module"](3,4)
setup += f"orb $1,{p['t']+16}\n"
# Stop receives only the object and returns a distinct failure per slot.
stub = probe.assemble("""
    mov 4(%esp),%eax
    mov 0x388c00,%ecx
    mov %eax,0x388c04(,%ecx,8)
    mov 0x4c2c1c,%edx
    mov %edx,0x388c08(,%ecx,8)
    incl 0x388c00
    mov 4(%eax),%eax
    ret $4
""")
setup += write(0x388a00,stub) + poke(0x388b48,0x388a00,4)
# Slots zero and three test exclusion and the upper loop boundary.
for slot,resource in [(0,0x56),(1,0x6a),(3,0x6b),(4,0x56),(6,0x61),(10,0x56)]:
    obj = 0x388d00 + slot*8
    at = 0x4c2960 + slot*12
    setup += poke(obj,0x388b00,4) + poke(obj+4,(-slot)&0xffffffff,4)
    setup += poke(at,0x80020000+resource,4) + poke(at+4,obj,4) + poke(at+8,slot+10,4)
sample = emit(0x388c00,4) + "mov 0x388c00,%ecx;shl $3,%ecx;mov $0x388c04,%esi;mov $0xe9,%dx;rep outsb\n"
sample += emit(0x4c2960,136) + emit(0x4c2c1c,4) + emit(0x5e1db0,4) + p["frame"]
tick = poke(0x388c00,0,4) + p["tick"] + sample
body = setup + tick*2 + poke(0x4b26ca,1,2) + tick
data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=p["level"],
    ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
    after_presentation=body,extra_modules=(p["archive"],probe.app/"Data"/"RES.004"),
    extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=40)
for _ in range(3):
    n, = struct.unpack_from("<I",data)
    objects = list(struct.iter_unpack("<Ii",data[4:4+n*8]))
    data = data[4+n*8:]
    hr,mask,frame = struct.unpack_from("<iII",data,136)
    print(f"    {{{{{', '.join('{0x48, '+hex(x)+', '+str(hr)+'}' for x,hr in objects)}}}, 0x{zlib.crc32(data[:136]):08x}, {hr}, 0x{mask:x}, 0x{frame:08x}}},")
    data = data[148:]
assert not data
