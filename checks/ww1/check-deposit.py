#!/usr/bin/env python3
"""Level 1 return in state 106, with a type 5 object at the carrier's cell."""
from pathlib import Path
import runpy
import struct

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
opening, archive, level, _ = overlay["camera_setup"](1, (156, 132), 0)
tick, call = loaded["timer_tick"](), loaded["call"]
opening += call(0x412ea8, 0x80010002, 0, 0, 0) + tick * 2
things, cells = 0x5044a0, 0x4f1f28
t, u = things + 124 * 4, 0x4ea7a0 + 120 * 25
base, item = things + 124 * 671, things + 124 * 672
crc, output = loaded["install_crc"]()


def checksum(ranges):
    code = "mov $-1,%eax\n"
    for at, size in ranges:
        code += f"mov ${at},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code + output


def prepare(total, value, direction, mode):
    # Allocate the first free type 5 record and link it under thing 4.
    body = opening + call(0x424264, 5, 0, 0, 0)
    body += "cmp $671,%eax; je 1f; ud2; 1:\n"
    # A zero subtype with owner zero would dispatch a trap before arrival.
    body += poke(base, 3, 1)
    body += poke(base + 4, 27 | (58 << 16), 4) + poke(base + 25, total, 2)
    body += call(0x425210, 671, 27, 58, 0)
    for slot in range(2 if mode == 1 else 1):
        number = 679 if slot else 672
        body += call(0x426cfc, 3, 0, 0, 37 if slot else value)
        body += f"cmp ${number},%eax; je 1f; ud2; 1: mov %ax,{u+22+2*slot}; orb $32,{things+124*number+16}\n"
    body += poke(u + 21, 106, 1) + poke(u + 20, direction, 1)
    body += poke(u + 84, 27 | (58 << 16), 4) + poke(t + 9, 0, 1)
    body += f"orb ${3 if mode == 2 else 2},{t+16}\n"
    if mode >= 3:
        # Preserve the occupants. Set the ground class to impassable.
        for dx, dy in ((0,-1),(1,-1),(1,0),(1,1),(0,1),(-1,1),(-1,0),(-1,-1)):
            at = cells + 2 * (192 * (58 + dy) + 27 + dx)
            body += f"andw $2047,{at}; orw $0xe000,{at}\n"
        if mode == 4:
            # The zero-extended 0xffff direction uses these two words.
            body += poke(0x4f3ac0, 0, 4)
    return body


sample = checksum(((t,124),(u,4),(u+12,108),(base,248),(things+124*679,124),(0x4b264c,1),(0x4b26d0,2)))
sample += checksum(((0x57a990,0x4800),(cells,0x12000),(0x4b3ae4,4),(0x5425b8,9*32)))
sample += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
sample += checksum(((loaded["PRESENTED_PIXELS"],307200),))
sample += emit(base+25,2) + emit(item+25,2) + emit(item+4,4) + emit(u+84,4) + emit(u+22,4)
sample += emit(item+16,1) + emit(u+21,1) + emit(t+16,1)
row = struct.Struct("<4I2H3I3B")
cases = [(1000,154,2,0),(65534,1,2,0),(65535,0,2,0),(65534,2,2,0)]
cases += [(65535,154,d,0) for d in range(8)]
cases += [(65535,65535,2,mode) for mode in (1,2,3,4)]
for total, value, direction, mode in cases:
    body = prepare(total, value, direction, mode)
    body += "mov $16,%eax; 7: push %eax\n" + tick + sample + "pop %eax; dec %eax; jnz 7b\n"
    data = overlay["present"](body, archive, level=level)
    assert len(data) == 16 * row.size
    rows = list(row.iter_unpack(data))
    first = rows[0]
    assert first[4] == min(total + value, 65535)
    assert first[5] == max(total + value - 65535, 0)
    assert not first[8] and not first[10]
    if mode >= 3:
        assert first[9] & 32
        assert first[7] == (0xf83af81b if mode == 3 else 27 | (58 << 16))
    print(f"    {{{total}, {value}, {direction}, {mode}, {{")
    for values in rows:
        print("        {" + ", ".join(f"0x{n:08x}" for n in values[:4]) + "},")
    print("    }},", flush=True)
