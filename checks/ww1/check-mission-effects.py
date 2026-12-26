#!/usr/bin/env python3
"""Generate mission_effects_refs.inc from Level 1 timers and spell input."""
from pathlib import Path
import runpy
import struct
import zlib

fixture = runpy.run_path(str(Path(__file__).with_name("effect-device.py")))
p, probe, loaded, menu, poke, emit, device = (
    fixture[k] for k in ("p","probe","loaded","menu","poke","emit","device"))
setup, archive, level, front = p["o"]["camera_setup"](1,(300,240),side=0)
setup += poke(0x4b7704,4,4) + poke(0x4b25a4,0x41fd58,4)
setup += menu["bind_archive_module"](3,4) + menu["bind_archive_module"](4,2)
t,u,h = 0x50451c,0x4ea818,0x5044a0+124*49
worker = [(t+4,0xa30068,4),(u+2,49,2),(u+21,12,1),(t+20,32,1),(t+8,0,1),(0x503f31,398,2)]
attack = [(u+21,1,1),(t+20,2,1),(t+37,3,1),(t+8,0,1),(t+24,3,1)]
spell = [(0x4b2640,1,2),(0x4b274c,1,2),(u+39,255,1),(t,21,1),(0x544122,0,1),(u+18,9,1)]
offscreen = [(0x5440e4,80,1),(0x5440e2,40,1),(0x4b266d,1,1)]
cases = [
    ("construction",worker),
    ("training",[(u+21,29,1),(t+21,64,1)]),
    ("ability off screen",[(u+21,20,1),(t+21,32,1)]+offscreen),
    ("foreign ability",[(u+21,20,1),(t+21,32,1),(t+24,3,1)]),
    ("research off screen",[(u+21,19,1),(t+21,8,1)]+offscreen),
    ("training off screen",[(u+21,25,1),(t+21,16,1)]+offscreen),
    ("house alert",attack+[(u+2,49,2),(h+24,1,1),(t+4,0xa30067,4)]),
    ("unit alert",attack+[(u+2,2,2),(t+4,0x3a0017,4)]+offscreen),
    ("visible hit",attack+[(u+2,2,2),(t+4,0x3a0017,4)]),
    ("spell hit",[(u+21,53,1),(u+18,60,1),(u+2,2,2),(u+41,58,1),(u+42,22,1),(t+8,2,1)]),
    ("low mana",spell),
]
for name,patches in cases:
    redraw = any(addr == 0x5440e4 for addr,_,_ in patches)
    body = p["palette"] + setup + "".join(poke(*patch) for patch in patches)
    if redraw:
        body += "mov $1,%eax;mov $0x41913c,%esi;call *%esi\n"
    if name == "low mana":
        body += loaded["click_message"](0x100,ord("C"),1)+p["tick"]
    body += device + poke(0x4b76b0,1,1) + poke(0x4b76b2,32,1)
    if name == "low mana": body += loaded["click_message"](0x100,ord("L"),1)
    body += p["tick"] + emit(0x388bdc,4)
    body += emit(0x388be0,4) + emit(0x388c00,4) + "mov 0x388c00,%ecx;mov $0x388c04,%esi;mov $0xe9,%dx;rep outsb\n"
    body += emit(0x4c2960,136)+emit(0x4c2c1c,4)+emit(0x4b6d84,1)+emit(0x5e0ad0,4)+emit(0x503f31,2)+emit(u+21,1)+emit(t+37,1)+p["frame"]
    # Capture the last lock's two spans. The full call log covers earlier buffers.
    body += """mov 0x388c00,%eax
        test %eax,%eax
        jz 1f
        cmp $72,%eax
        je 2f
        cmp $168,%eax
        je 2f
        ud2
    2:  mov 0x388bfc,%esi
        mov 0x388c0c-72(%eax),%ecx
        add $16,%ecx
        mov $0xe9,%dx
        rep outsb
    1:
    """
    data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=level,
        ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
        after_presentation=body,extra_modules=(archive,probe.app/"Data"/"RES.004",probe.app/"Data"/"RES.002"),
        extra_stubs={**menu["STUBS"],"MapVirtualKeyA":runpy.run_path(str(Path(__file__).with_name("check-input.py")))["MAP_VIRTUAL_KEY"]},timeout=40)
    early,caller,size = struct.unpack_from("<III",data)
    calls = list(struct.iter_unpack("<IIi",data[12:12+size]))
    data = data[12+size:]
    pcm = data[153:]
    assert len(calls) in (0,6,14)
    assert len(pcm) == (calls[-6][2]+16 if calls else 0)
    checksum = zlib.crc32(pcm[:-23]+pcm[-7:])
    frame, = struct.unpack_from("<I",data,149)
    changes = ", ".join(f"{{{addr:#x}, {value:#x}, {width}}}" for addr,value,width in patches)
    events = ", ".join(f"{{0x{tag:x}, 0x{obj:x}, {arg}}}" for tag,obj,arg in calls)
    print(f'    {{"{name}", {{{changes}}}, {int(redraw)}, {int(name=="low mana")},')
    print(f"     {{{events}}}, 0x{zlib.crc32(data[:149]):08x}, 0x{checksum:08x}, 0x{frame:08x}}}, // {early:#x} {caller:#x}",flush=True)
