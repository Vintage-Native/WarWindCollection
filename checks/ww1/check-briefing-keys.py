#!/usr/bin/env python3
"""Check briefing keys on the first page and a prepared selection."""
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
stubs["GetKeyState"] = "xorl %eax,%eax\ncmpl $16,4(%esp)\njne 1f\nmovl 0x388c80,%eax\n1: ret $4"
edit += menu["tick"](menu["OPTIONS"],62)
for event in (0x200,0x201,0x202):
    edit += menu["pointer"](event,(375,420))
edit += menu["tick"](menu["BRIEFING"],124)
name = 0x4ea7a0 + 120*36 + 43
edit += poke(0x5044a2 + 124*101,36,2)
steps = []
for selected,page,flag,initial,keys in [
        (0,0,0,"abc",[65,8,13,27]), (101,1,0,"abc",[65,8]),
        (101,0,1,"abc",[65,8]), (101,0,2,"",[8,65,66,49,32,9,13,27,8]),
        (101,0,0,"",[87]*16), (101,0,0,"i"*39,[65,8])]:
    for i,key in enumerate(keys):
        shift = int(key in (66,87))
        edit += poke(0x4b6f14,selected,4)+poke(0x4b6f1c,page,1)+poke(0x4b33c8,flag,4)
        edit += poke(0x388c80,shift*0x8000,4)
        if not i:
            for j,v in enumerate(struct.unpack("<10I",initial.encode().ljust(40,b"\0"))):
                edit += poke(name+4*j,v,4)
        edit += menu["call"](menu["BRIEFING"],0x100,key)
        edit += "movl %eax,0x388c00\n"+emit(0x388c00,4)+emit(name,40)
        steps.append((selected,page,flag,key,shift,initial if not i else None))
data = probe.run(edit,stubs=stubs,modules=modules,timeout=100)
assert len(data) == 44*len(steps),len(data)
rows = []
for i,(selected,page,flag,key,shift,initial) in enumerate(steps):
    result,value = struct.unpack_from("<I40s",data,44*i)
    seed = 'nullptr' if initial is None else f'"{initial}"'
    rows.append(f'    {{{selected},{page},{flag},{key},{shift},{seed},{result},0x{zlib.crc32(value):08x}u}},\n')
    print(key,result,value.rstrip(b"\0"))
if args.generate:
    args.generate.write_text("".join(rows))
