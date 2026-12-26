#!/usr/bin/env python3
"""Capture mission titles, roster portraits and selection outlines."""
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
snapshot = f"movl {front+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
capture = emit(0x4b74b8,4)+emit(0x4b6f18,4)+emit(0x4b6f40,36)+emit(0x544016,90)+emit(0x4b6f1c,1)+emit(0x4b74ce,2)+snapshot
edit += capture
types = (12,22,32,42,52,55,58,61)
for i,kind in enumerate(types):
    edit += poke(0x5e18a0+124*i,kind,1)
cases = [(1,0,0,6),(1,255,0,-1),(1,255,85,-1),(1,255,170,-1),
         (2,129,128,3),(3,24,8,-1),(4,66,64,-1),(5,36,4,-1),(6,255,255,-1)]
for step,(mission,slots,marks,pressed) in enumerate(cases):
    edit += poke(0x4b66e8,mission,4)+poke(0x4b74b8,pressed & 0xffffffff,4)
    for i in range(8):
        edit += poke(0x4b6f20+4*i,slots>>i & 1,4)+poke(0x4b6f40+4*i,marks>>i & 1,4)
    edit += menu["tick"](menu["BRIEFING"],186+62*step)
    edit += capture
edit += poke(0x4b6f18,0xffffffff,4)
for i in range(8):
    edit += poke(0x4b6f40+4*i,0,4)+poke(0x4b6f20+4*i,int(i==0),4)
clicks = []
for x in (30,443,443,30,30):
    for event in (0x200,0x201,0x202):
        edit += menu["pointer"](event,(x,400))
        edit += menu["tick"](menu["BRIEFING"],186+62*(len(cases)+len(clicks)))+capture
        clicks.append((6,x,400,event))
# Mission index 2 allows a single slot. Advance, dismiss the notice,
# fill the quota, try a second slot, deselect and switch slots.
edit += poke(0x4b66e8,2,4)
for x in (510,30,10,30,10,443,30,443,510,580,580):
    for event in (0x200,0x201,0x202):
        edit += menu["pointer"](event,(x,420))
        edit += menu["tick"](menu["BRIEFING"],186+62*(len(cases)+len(clicks)))+capture
        clicks.append((2,x,420,event))
data = probe.run(edit,stubs=stubs,modules=modules,timeout=100)
frame = struct.Struct("<i133s307200s")
assert len(data) == frame.size*(1+len(cases)+len(clicks)),len(data)
rows = []
inputs = [(*case,0,0,0) for case in [(0,0,0,-1),*cases]]
inputs.extend((mission,1,0,-1,x,y,event) for mission,x,y,event in clicks)
for step,(mission,slots,marks,pressed,x,y,event) in enumerate(inputs):
    result,state,pixels = frame.unpack_from(data,frame.size*step)
    rows.append(f'    {{{mission},{slots},{marks},{pressed},{x},{y},{event},{result},'
                f'0x{zlib.crc32(state):08x}u,0x{zlib.crc32(pixels):08x}u}},\n')
print("".join(rows),end="")
if args.generate:
    args.generate.write_text("".join(rows))
