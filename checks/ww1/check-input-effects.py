#!/usr/bin/env python3
"""Generate input_effects_refs.inc from click and drag gestures with effects enabled."""
from pathlib import Path
import os
import runpy
import struct
import subprocess
import sys
import zlib

fixture = runpy.run_path(str(Path(__file__).with_name("effect-device.py")))
p, probe, loaded, menu, poke, emit, write, device = (
    fixture[k] for k in ("p","probe","loaded","menu","poke","emit","write","device"))
buildings = "--buildings" in sys.argv
activity = "--activity" in sys.argv
setup, archive, level, front = p["o"]["camera_setup"](22 if buildings else 1, (300,240), side=3 if buildings else 0)
setup += poke(0x4b7704,4,4) + poke(0x4b25a4,0x41fd58,4)
setup += menu["bind_archive_module"](3,4) + menu["bind_archive_module"](4,2)
setup += p["tick"]*2
setup += write(0x4789ec,probe.assemble("ret"))
cases = [(0,276,264,276,264),(0,245,275,245,275),(0,191,234,376,374),(1,170,250,170,250),
         (1,340,250,340,250),(1,160,200,160,200),(2,510,420,510,420)]
# The loaded-mission harness patches the shared WW.EXE image, including
# cursor routines that the menu harness needs intact.
briefing = "--briefing" in sys.argv
if buildings:
    cases = [(3,144,218,144,218),(3,324,155,324,155),(4,144,218,144,218)]
elif activity:
    cases = [(0,550,256,550,256),(0,605,256,605,256)]
else:
    cases = cases[-1:] if briefing else cases[:-1]
for mode,x,y,u,v in cases:
    if mode == 2:
        fixture = runpy.run_path(str(Path(__file__).with_name("menu-display.py")))
        q, front = fixture["probe"], fixture["front"]
        q.put(front + 0x108,struct.pack("<I",front + 0xd80))
        q.put(front + 0xd80,q.assemble("xor %eax,%eax;ret $4"))
        modules = fixture["modules"] + [q.app/"Data"/"RES.002"]
        os.environ["QEMU_MEMORY"] = str(64 + (sum(a.stat().st_size for a in modules) >> 20))
        body = fixture["body"] + menu["bind_archive_module"](3,2)
        body += menu["tick"](menu["MAIN"],0) + menu["message"](0x100,0x70,1)
        body += menu["tick"](menu["OPTIONS"],62)
        for msg in (0x200,0x201,0x202):
            body += menu["pointer"](msg,(375,420))
        body += menu["tick"](menu["BRIEFING"],124)
    else:
        body = p["palette"] + setup
    body += device + poke(0x4b76b0,1,1) + poke(0x4b76b2,32,1)
    if mode == 4:
        # Level 22 thing 1, house slot 1, HP below the word at +5.
        body += poke(0x503f31, 1, 2) + poke(0x503f34, 2, 2)
    if mode == 1:
        body += poke(0x4b2648,1,4)+poke(0x4ba514,60,4)+poke(0x4ba520,1,4)
    for msg,pos in [(0x200,(x,y)),(0x201,(x,y)),(0x200,(u,v)),(0x202,(u,v))]:
        body += menu["pointer"](msg,pos)
        if msg == 0x201: body += emit(0x388c00,4)
    body += emit(0x388be0,4) + emit(0x388c00,4) + "mov 0x388c00,%ecx;mov $0x388c04,%esi;mov $0xe9,%dx;rep outsb\n"
    body += emit(0x4c2960,136) + emit(0x4c2c1c,4) + emit(0x4b2704,4) + emit(0x4b274c,2)
    # The controlled lock returns two spans with a 16-byte gap.
    body += "cmpl $72,0x388c00;je 1f;ud2;1: mov 0x388bfc,%esi;mov 0x388c0c,%ecx;add $16,%ecx;mov $0xe9,%dx;rep outsb\n"
    if mode == 2:
        body += menu["tick"](menu["BRIEFING"],186)
        body += f"mov {front+4},%esi;mov $307200,%ecx;mov $0xe9,%dx;rep outsb\n"
        data = q.run(body,stubs=menu["STUBS"],modules=modules,timeout=40)
        data = data[:-307200] + struct.pack("<I",zlib.crc32(data[-307200:]))
    else:
        body += p["tick"] + p["frame"]
        data = loaded["original"](0,render="sequence",variable_pitch=True,scenario=level,
            ground_click=False,reset_visibility=True,after_click=poke(0x4b6e84,5,4),
            after_presentation=body,extra_modules=(archive,probe.app/"Data"/"RES.004",probe.app/"Data"/"RES.002"),
            extra_stubs=menu["STUBS"],timeout=40)
    down,caller,size = struct.unpack_from("<III",data)
    calls = list(struct.iter_unpack("<IIi",data[12:12+size]))
    data = data[12+size:]
    pcm = data[146:-4]
    if buildings:
        assert down == 0 and caller == 0x41cab5
    if activity:
        assert down == 72 and caller == (0x41ebd9 if x == 550 else 0x41ec58)
    assert len(calls) == 6 and len(pcm) == calls[0][2]+16
    checksum = zlib.crc32(pcm[:-23]+pcm[-7:])
    frame, = struct.unpack("<I",data[-4:])
    events = ", ".join(f"{{0x{t:x}, 0x{obj:x}, {arg}}}" for t,obj,arg in calls)
    print(f"    {{{mode}, {x}, {y}, {u}, {v}, {down//12}, {{{events}}}, 0x{zlib.crc32(data[:146]):08x}, 0x{checksum:08x}, 0x{frame:08x}}}, // {caller:#x}",flush=True)
if not briefing and not buildings and not activity:
    for group in ("--briefing", "--buildings", "--activity"):
        subprocess.run([sys.executable, "-I", __file__, group], check=True)
