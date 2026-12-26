#!/usr/bin/env python3
"""Level 1 movement. Replay two walking units inside house 49."""
import argparse
from pathlib import Path
import runpy
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
base = runpy.run_path(str(here / "check-detour-turns.py"))
overlay, loaded, emit, poke, probe = (base[k] for k in ("overlay", "loaded", "emit", "poke", "probe"))
opening, archive, level = (base[k] for k in ("opening", "archive", "level"))
call, poke_bytes = loaded["call"], loaded["startup"]["poke_bytes"]
T, U = base["T"], base["U"]
timers = 14
# House 49 has a 3x3 footprint. Use the top row and either side of the centre.
starts = [(104, 164), (104, 164), (104, 163), (105, 163),
          (104, 163), (105, 163), (105, 163), (106, 164)]
offsets = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]


def actor(i, x, y, heading, owner):
    sx, sy, slot = (24, 57, 1) if i == 1 else (22, 58, 23)
    t, u = T + 124 * i, U + 120 * slot
    dx, dy = offsets[heading]
    goal = x + 3 * dx + ((y + 3 * dy) << 16)
    # Both chain operations take AX actor, DL x and BL y. The single
    # point at 0x4403d0 (EAX cell) is installed by 0x42da38 (AX actor,
    # EDX point). 0x43a850 takes AX actor. These calls use plain RET.
    body = call(0x4253ec, i, sx, sy, 0) + poke(t + 4, x + (y << 16), 4) + poke(t + 24, owner, 1)
    body += call(0x425210, i, x, y, 0) + poke(u + 20, heading, 1) + poke(u + 84, goal, 4)
    body += call(0x4403d0, goal, 0, 0, 0)
    body += f"mov %eax,%edx; mov ${i},%eax; mov $0x42da38,%esi; call *%esi\n"
    return body + call(0x43a850, i, 0, 0, 0)


def observe(site, index, target):
    # Record AX then tail-call the original target with the return address intact.
    code = 0x388000 + 32 * index
    stub = probe.assemble(f"mov %ax,{0x388700 + index * 2}; push ${target}; ret")
    return poke_bytes(code, stub) + poke(site + 1, (code - site - 5) & 0xffffffff, 4)


opening += poke(0x5440e2, 0x609c304e, 4) + poke(0x4b266d, 1, 1)
for row in range(78, 87):
    opening += poke(0x545190 + 12 * row + 4, 0, 4)
for j, site in enumerate((0x438602, 0x438618, 0x43880c, 0x43862e, 0x4385d8, 0x4385f6)):
    opening += observe(site, j, 0x43a678 if j < 4 else 0x4725a8)
cases = [(owner, owner, d, (d + 4) % 8) for owner in (1, 3) for d in range(8)]
cases += [(a, b, d, (d + 4) % 8) for a, b in ((1, 3), (3, 1)) for d in (2, 4)]
cases += [(a, a, d, d) for a in (1, 3) for d in (2, 4)]
extra = [(T + 124 * n + 71, 4) for n in (1, 2)] + [(T + 49 * 124, 38)]
frame = "mov $0x388700,%edi; xor %eax,%eax; mov $3,%ecx; rep stosl\n" + base["frame"]
frame += base["checksum"](extra)
frame += "mov $0x5425c1,%esi; imul $9,0x4b3ae4,%ecx; test %ecx,%ecx; jz 1f\n"
frame += f"mov ${base['crc']},%ebx; call *%ebx\n1:\n" + base["output"]
frame += emit(0x388700, 12)
record = struct.Struct("<B8I6H")
rows = []
for i, (a, b, d, e) in enumerate(cases):
    x, y = starts[d]
    dx, dy = offsets[d]
    body = opening + actor(1, x, y, d, a) + actor(2, x + dx, y + dy, e, b)
    body += call(0x41913c, 1)
    body += f"mov ${timers},%eax\nagain: push %eax\n" + frame + "pop %eax; dec %eax; jnz again\n"
    data = overlay["present"](body, archive, level=level)
    assert len(data) == timers * record.size
    rows.append(f"    {{{a}, {b}, {d}, {e}, {x}, {y}, {{")
    for tick, row in enumerate(record.iter_unpack(data), 1):
        status, visits, order, cell, rng, state, hit, pixels, events, *calls = row
        if tick == 1:
            print(i, a, b, d, e, calls, flush=True)
            if d == e:
                assert calls[3] == 1
            elif a == 1 or b == 1:
                assert calls[1:3] == [1, 2]
            elif d in (2, 6):
                assert calls[0] == 1 and calls[2] == 2
            elif d in (0, 1, 7):
                assert calls[4] == 1
            else:
                assert calls[5] == 2
        rows.append(f"        {{{{{status}, {visits}, {order}, {cell}, 0x{rng:08x}, 0x{state:08x}, "
                    f"0x{hit:08x}, 0x{pixels:08x}}}, 0x{events:08x}}},")
    rows.append("    }},")
refs = "\n".join(rows) + "\n"
if args.generate:
    args.generate.write_text(refs)
else:
    assert (here.parents[1] / "source/ww1/core/house_movement_refs.inc").read_text() == refs
    print(f"Matched {len(cases) * timers} timers")
