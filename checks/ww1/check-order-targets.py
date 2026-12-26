#!/usr/bin/env python3
"""Emit order_target_refs.inc from the mode 1 branch of WW.EXE."""
from pathlib import Path
import runpy
import struct

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, emit = o["poke"], o["emit"]
base, cell = 0x5044a0, 0x4f1f28 + 384*57 + 48
# In the guest only, return the two locals at dispatch instead of issuing
# the order. mov eax,[esp+24h]; mov edx,[esp+8]; jmp 42875c (epilogue).
setup = "".join(poke(0x428326+i, b, 1) for i,b in enumerate(
    bytes.fromhex("8b442424 8b542408 e929040000")))
setup += poke(0x4b33ac, 0, 4) + poke(0x4b342c, 1, 1)
for index, thing in enumerate((4, 1)):
    for k, word in enumerate((thing, 240, 264, 252, 276)):
        setup += poke(0x4c2de8 + 10*index + 2*k, word, 2)
setup += poke(base+496, 0x200, 2) + poke(base+496+24, 2, 1)
# Head, kind 5 subtype and flags, kind 4 flags and horizontal offset.
tiles = [(0,0,0,0,0), (3,0,0,0,0), (3,0,0,0,1), (3,0,0,0,2),
         (3,0,0,32,0), (2,0,0,0,0), (2,1,0,0,0), (2,2,0,0,0),
         (2,3,0,0,0), (2,1,32,0,0)]
for count, kind, sub, owner in [(0,2,0,1), (2,2,0,1), (2,2,0,2)] + [
        (2,1,s,p) for s in (23,24,25) for p in (1,2)]:
    body = setup + poke(0x4b33b0, count, 2)
    body += poke(base+124, sub | kind<<8, 2) + poke(base+148, owner, 1)
    for head, subtype, flags, bridge, dx in tiles:
        body += poke(cell, 0xf800 | head, 2)
        for i, code, link, mask, offset in [(2,0x500+subtype,3,flags,0), (3,0x400,0,bridge,dx)]:
            t = base + 124*i
            body += poke(t, code, 2) + poke(t+4, (24-offset) | 57<<16, 4)
            body += poke(t+14, link, 2) + poke(t+16, mask, 4)
        for space in (0,1):
            body += poke(0x4b2770, space, 1)
            body += ("mov $57,%eax; mov $24,%edx; mov $1,%ebx; mov $0xfc0114,%ecx; "
                     "mov $0x428004,%esi; call *%esi; mov %ax,0x388600; mov %dx,0x388602;\n")
            body += emit(0x388600, 4)
    raw = o["loaded"]["original"](0, scenario=o["scenario"], ground_click=False, after_click=body)
    for j, tile in enumerate(tiles):
        values = struct.unpack_from("<4H", raw, 8*j)
        print("    {" + ", ".join(map(str, (count, kind, sub, owner, *tile, *values))) + "},")
