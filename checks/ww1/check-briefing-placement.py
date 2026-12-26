#!/usr/bin/env python3
"""Cycle live candidates and place or exchange Hall of Heroes records."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
fixture = runpy.run_path(str(Path(__file__).with_name("menu-display.py")))
menu, probe, poke, emit, body, front, modules = (
    fixture[k] for k in ("menu", "probe", "poke", "emit", "body", "front", "modules"))
# 0x413ab4 releases the old cursor save surfaces on each cursor change.
probe.put(front + 0x108, struct.pack("<I", front + 0xd80))
probe.put(front + 0xd80, probe.assemble("xorl %eax,%eax\nret $4"))
body += menu["tick"](menu["MAIN"],0)
edit = body + menu["message"](0x100, 0x70, 1)
stubs = dict(menu["STUBS"])
edit += menu["tick"](menu["OPTIONS"],62)
for event in (0x200,0x201,0x202):
    edit += menu["pointer"](event,(375,420))
edit += menu["tick"](menu["BRIEFING"],124)
edit += poke(0x4b66e8,1,4)+poke(0x4b342c,1,1)+poke(0x544122,0,1)
T,U = 0x5044a0,0x4ea7a0
for i,kind in enumerate((13,12,23,14,15,16)):
    t,u = T+124*(101+i),U+120*(36+i)
    edit += poke(t,kind,1)+poke(t+1,2,1)+poke(t+2,36+i,2)
    edit += poke(t+16,0 if i==5 else 128,1)+poke(t+24,2 if i==4 else 1,1)
    edit += poke(u,101+i,2)+poke(u+16,30+i,2)+poke(u+43,65+i,1)+poke(u+83,7,1)
    for j in range(2):
        item = 301+2*i+j
        edit += poke(u+22+2*j,item,2)+poke(T+124*item+1,6,1)
        edit += poke(T+124*item+8,84+2*j,1)+poke(T+124*item+10,0x800100ca,4)
        edit += poke(T+124*item+25,item,2)

fields = [(0x4b6f14,8),(0x4b6f20,64),(0x4b26d0,2),(T,124*3),(T+124*101,124*6),
          (U+120*36,120*6),(T+124*301,124*12),(0x5e0ca8,248*2),(0x5e14e0,120*2),(0x5e18a0,124*2)]
snapshot = "".join(emit(a,n) for a,n in fields)
snapshot += f"movl {front+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
steps = []
for index,(x,y) in enumerate([(520,350),(450,365),(450,345),(450,365),(520,350),
                              (30,400),(520,350),(89,400),(520,350),(450,365)]):
    if index == 6:
        # A restored carried item is represented by sentinel 0x801.
        edit += poke(0x5e14e0+22,0x801,2)+poke(0x5e14e0+24,0x801,2)
    for event in (0x200,0x201,0x202):
        steps.append((x,y,event,index==6 and event==0x200))
        edit += menu["pointer"](event,(x,y))+menu["tick"](menu["BRIEFING"],124+62*len(steps))+snapshot
data = probe.run(edit,stubs=stubs,modules=modules,timeout=100)
size = sum(n for _,n in fields)
frame = struct.Struct(f"<{size}s307200s")
assert len(data) == frame.size*len(steps),len(data)
rows = []
for (x,y,event,restore),(records,pixels) in zip(steps,frame.iter_unpack(data)):
    hero,slot = struct.unpack_from("<ii",records)
    rows.append(f'    {{{x},{y},{event},{int(restore)},{hero},{slot},0x{zlib.crc32(records):08x}u,'
                f'0x{zlib.crc32(pixels):08x}u}},\n')
print("".join(rows),end="")
if args.generate:
    args.generate.write_text("".join(rows))
