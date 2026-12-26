#!/usr/bin/env python3
"""Capture Hall of Heroes right clicks and the editable hero panel."""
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
stubs["MapVirtualKeyA"] = "movl 4(%esp),%eax\nret $8"
edit += menu["tick"](menu["OPTIONS"],62)
for event in (0x200,0x201,0x202):
    edit += menu["pointer"](event,(375,420))
edit += menu["tick"](menu["BRIEFING"],124)
edit += poke(0x4b66e8, 1, 4)
# Subtype, health, magic, five upgrade bits, six skill bits, item mask.
heroes = [(12,10,0,0,0,0), (22,101,0,31,63,0), (32,0,0,8,5,1),
          (47,22,31,16,34,2), (21,60,121,23,51,3), (52,20,0,0,2,0)]
for i,(kind,hp,magic,upgrades,skills,items) in enumerate(heroes):
    unit = 0x5e14e0 + 120*i
    edit += poke(0x4b6f20+4*i,1,4)+poke(0x5e18a0+124*i,kind,1)
    edit += poke(unit+16,hp,2)+poke(unit+18,magic,1)
    edit += poke(unit+35,upgrades,1)+poke(unit+39,skills,1)
    if i != 2:
        edit += poke(unit+43,0x00636261,4)
    for j in range(2):
        if items & (1 << j):
            item = 0x5e0ca8+124*(2*i+j)
            edit += poke(unit+22+2*j,1+j,2)+poke(item+8,84+2*j,1)+poke(item+10,0x800100ca,4)

steps = []
def step(x, event, key=0):
    global edit
    steps.append((x,event,key))
    edit += menu["message"](event,key,1) if key else menu["pointer"](event,(x,400))
    edit += menu["tick"](menu["BRIEFING"],124+62*len(steps))
    edit += "".join(emit(a,4) for a in (0x4b33c8,0x4b6f74,0x4b6f18,0x4b74b8))
    edit += f"movl {front+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"

for event in (0x200,0x204,0x205,0x201,0x202,0x204,0x205):
    step(30,event)
for x in (89,148,207,266,325,443,10):
    for event in (0x200,0x204,0x205):
        step(x,event)
# An empty selected slot also suppresses the occupied target.
for x in (443,30):
    for event in (0x200,0x201,0x202):
        step(x,event)
    for event in (0x200,0x204,0x205):
        step(89,event)
# Editing uses live thing and unit records, not the saved slot.
edit += poke(0x4b6f14,101,4)+poke(0x5044a0+124*101,12,1)+poke(0x5044a2+124*101,36,2)
edit += poke(0x4ea7a0+120*36+16,75,2)
for key in (65,66,8):
    step(0,0x100,key)
for event in (0x200,0x204,0x205):
    step(89,event)
data = probe.run(edit,stubs=stubs,modules=modules,timeout=100)
frame = struct.Struct("<4i307200s")
assert len(data) == frame.size*len(steps),len(data)
rows = []
for (x,event,key),(right,target,selected,pressed,pixels) in zip(steps,frame.iter_unpack(data)):
    rows.append(f'    {{{x},{event},{key},{right},{target},{selected},{pressed},0x{zlib.crc32(pixels):08x}u}},\n')
print("".join(rows),end="")
if args.generate:
    args.generate.write_text("".join(rows))
