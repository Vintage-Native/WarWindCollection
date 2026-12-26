#!/usr/bin/env python3
"""Re-enter the briefing with prepared post-mission units."""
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
T,U = 0x5044a0,0x4ea7a0
# Retain unmarked slot 0, restore slot 1, drop absent slot 2.
edit += poke(0x4b66e8,1,4)+poke(0x4b342c,1,1)+poke(0x544122,0,1)+poke(0x544192,105,2)
for i in range(3):
    edit += poke(0x4b6f20+4*i,1,4)+poke(0x4b6f40+4*i,int(i!=0),4)
    edit += poke(0x5e18a0+124*i,20,1)+poke(0x5e14e0+120*i+43,77+i,1)
    edit += poke(0x5e0ca8+248*i,99,1)
for i,(kind,status,slot) in enumerate([(13,2,0),(14,3,0),(15,0,2),(12,0,3),(12,0,0),(16,0,0)]):
    t,u = T+124*(101+i),U+120*(36+i)
    edit += poke(t,kind,1)+poke(t+1,2,1)+poke(t+2,36+i,2)
    edit += poke(t+16,128,1)+poke(t+24,1,1)
    edit += poke(u,101+i,2)+poke(u+16,30+i,2)+poke(u+21,status,1)
    edit += poke(u+43,65+i,1)+poke(u+83,slot,1)
    for j in range(2):
        item = 301+2*i+j
        edit += poke(u+22+2*j,item,2)+poke(T+124*item+1,6,1)
        edit += poke(T+124*item+8,84+2*j,1)+poke(T+124*item+10,0x800100ca,4)
        edit += poke(T+124*item+25,item,2)
fields = [(0x4b6f14,80),(T+124*101,124*6),(U+120*36,120*6),(0x5e0bb0,0x114c)]
sample = "".join(emit(a,n) for a,n in fields)
sample += f"movl {front+4},%esi\nmovl $307200,%ecx\nmovw $0xe9,%dx\nrep outsb\n"
cases = [(0,1),(0,0),(2,0)]
for i,(mode,skip) in enumerate(cases):
    edit += poke(0x4b66ec,mode,4)+poke(0x61a1e0,skip,4)
    if i == 1:
        edit += poke(0x4b6f44,1,4)+poke(0x4b6f48,1,4)
    edit += menu["call"](menu["BRIEFING"],0x1402,0)
    edit += menu["tick"](menu["BRIEFING"],186+62*i)+sample
data = probe.run(edit,stubs=stubs,modules=modules,timeout=100)
frame = struct.Struct("".join(f"{n}s" for _,n in fields)+"307200s")
assert len(data) == frame.size*len(cases),len(data)
rows = []
for (mode,skip),parts in zip(cases,frame.iter_unpack(data)):
    hero = struct.unpack_from("<I",parts[0])[0]
    rows.append(f'    {{{mode},{skip},{hero},' + ','.join(f'0x{zlib.crc32(p):08x}u' for p in parts)+'},\n')
print("".join(rows),end="")
if args.generate:
    args.generate.write_text("".join(rows))
