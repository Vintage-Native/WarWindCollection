#!/usr/bin/env python3
"""Level 64. Compare the order issued by vehicle 81 and its first twelve timers."""
import argparse
from pathlib import Path
import runpy
import struct

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--generate", type=Path)
args = parser.parse_args()
here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (overlay[key] for key in ("loaded", "emit", "poke", "probe"))
opening, archive, level, _ = overlay["camera_setup"](64, (156, 132), 1)
opening += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
T, C, U = 0x5044a0, 0x4e9800, 0x4ea7a0
t, c = T + 124 * 81, C + 40 * 6
opening += poke(t + 24, 2, 1) + poke(c + 32, 5, 4)
opening += poke(t + 19, 128, 1) + poke(t + 18, 16, 1) + poke(t + 37, 7, 1)
opening += poke(0x5440e5, 124, 1) + poke(0x5440e4, 172, 1)
opening += poke(0x5440e3, 62, 1) + poke(0x5440e2, 86, 1) + poke(0x4b266d, 1, 1)
for row in range(88, 96):
    opening += poke(0x545190 + 12 * row + 8, 0, 4)

poke_bytes = loaded["startup"]["poke_bytes"]
# Save the order operands issued by 81 at 0x495a63 while preserving the return address.
opening += poke_bytes(0x388500, probe.assemble("""
    pushfl
    cmpw $81,%dx
    jne 1f
    mov %ecx,0x388600
    push %eax
    mov 12(%esp),%eax
    mov %eax,0x388604
    pop %eax
1:  popfl
    push $0x48a684
    ret
"""))
opening += poke(0x495a64, (0x388500 - 0x495a68) & 0xffffffff, 4)

# Car positions and HP, then HP for 83, 84 and 86. Zero leaves a neutral actor.
cases = [
    (128, 186, 40, 134, 187, 20, 0, 0, 0),
    (128, 186, 20, 134, 187, 40, 0, 0, 0),
    (128, 186, 40, 134, 187, 40, 0, 0, 0),
    (134, 185, 40, 134, 186, 40, 0, 0, 0),
    (134, 186, 40, 135, 181, 20, 0, 0, 0),
    (128, 186, 1, 134, 187, 1, 55, 0, 0),
    (128, 186, 1, 134, 187, 1, 55, 8, 0),
    (128, 186, 1, 134, 187, 1, 55, 8, 35),
    (128, 186, 0, 134, 187, 0, 55, 8, 0),
    (128, 186, 0, 134, 187, 0, 25, 8, 35),
    (128, 186, 0, 134, 187, 0, 35, 25, 35),
    (128, 186, 0, 134, 187, 0, 50, 25, 35),
    (128, 186, 0, 134, 187, 0, 35, 25, 50),
]
# Observer flags, unit 83 tier and visibility bit, then the same two
# fields and subtype for 86. Unit 83 is outside the tier 1 and 2 masks.
cases = [case + (8, 0, 16, 0, 16, 11) for case in cases]
for tier, bit, flags in ((1, 0, 0), (1, 0, 8), (2, 0, 0), (2, 0, 8),
                         (3, 0, 8), (4, 0, 8), (4, 16, 8)):
    cases.append((126, 186, 2, 134, 187, 1, 2, 0, 20, flags, tier, bit, 0, 16, 11))
for tier in (1, 2, 3):
    cases.append((126, 186, 2, 134, 187, 1, 3, 0, 2, 0, 0, 16, tier, 0, 11))
# Subtype 12 (category 1) should end the search before the weaker unit 83.
for subtype in (11, 12):
    cases.append((126, 186, 2, 134, 187, 1, 3, 0, 25, 8, 0, 16, 4, 16, subtype))
timers = 12


def place(x, y):
    # 0x48a684 takes EAX mode, DX subtype, BX 101, CX 0, cell on stack, RET 4.
    return (f"push ${y * 192 + x}; mov $1,%eax; mov $2,%edx;"
            "mov $101,%ebx; xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi\n")


fields = [(t, 40), (c, 4), (c + 12, 28), (0x4b3ae4, 4), (0x57a990, 0x4800)]
for actor, slot in ((72, 1), (97, 2), (83, 55), (84, 56), (86, 58)):
    fields.append((T + 124 * actor, 32))
    fields.append((C + 40 * slot + 21, 1) if slot < 3 else (U + 120 * slot + 16, 2))
frame = poke(0x388600, 0, 4) + poke(0x388604, 0, 4) + loaded["timer_tick"]()
frame += emit(0x388600, 8) + emit(0x587b13 + 0x7628 * 2 + 4, 4)
frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
frame += emit(c + 2, 2) + emit(t + 25, 2)
crc, output = loaded["install_crc"]()


def checksum(regions):
    code = "mov $-1,%eax\n"
    for addr, size in regions:
        code += f"mov ${addr},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code


frame += checksum(fields)
# Include the first and last route cells without comparing heap addresses.
for link in (c + 4, c + 8):
    frame += f"mov {link},%esi; test %esi,%esi; jz 1f; mov (%esi),%esi\n"
    frame += f"1: push %esi; mov %esp,%esi; mov $4,%ecx; mov ${crc},%ebx; call *%ebx; pop %esi\n"
frame += output + checksum(((0x5425a8, 4), (0x4b33ac, 12), (0x4c2de8, 0x1400))) + output
frame += checksum(((loaded["PRESENTED_PIXELS"], 307200),)) + output
record = struct.Struct("<4I2H3I")
rows = []
for i, case in enumerate(cases):
    x, y, h, v, w, l, hp83, hp84, hp86, flags, tier83, bit83, tier86, bit86, subtype = case
    body = opening + place(x, y) + place(v, w)
    for actor, slot, hp in ((72, 1, h), (97, 2, l), (83, 55, hp83), (84, 56, hp84), (86, 58, hp86)):
        if not hp:
            continue
        body += poke(T + 124 * actor + 24, 1, 1)
        if slot < 3:
            body += poke(C + 40 * slot + 21, hp, 1)
        else:
            tier, bit = {83: (tier83, bit83), 84: (0, 16), 86: (tier86, bit86)}[actor]
            body += poke(T + 124 * actor + 17, bit, 1) + poke(U + 120 * slot + 16, hp, 2)
            body += poke(U + 120 * slot + 30, tier, 1)
    body += poke(0x544194 + 257, flags, 1) + poke(T + 124 * 86, subtype, 1)
    body += "mov $1,%eax; mov $0x41913c,%esi; call *%esi\n"
    body += f"mov ${timers},%eax\nagain: push %eax\n" + frame + "pop %eax; dec %eax; jnz again\n"
    raw = overlay["present"](body, archive, level=level)
    assert len(raw) == timers * record.size
    rows.append("    {{" + ", ".join(map(str, cases[i])) + "}, {")
    for tick, row in enumerate(record.iter_unpack(raw), 1):
        target, cell, stored, rng, victim, position, state, hit, pixels = row
        if tick == 1:
            assert target and (target, cell) == (victim, position)
            print(f"{i}: order 1 to {target} at {cell % 192},{cell // 192}", flush=True)
        rows.append(f"        {{{target}, {cell}, 0x{stored:08x}, 0x{rng:08x}, 0x{state:08x}, "
                    f"0x{hit:08x}, 0x{pixels:08x}}},")
    rows.append("    }},")
refs = "\n".join(rows) + "\n"
if args.generate:
    args.generate.write_text(refs)
else:
    assert (here.parents[1] / "source/ww1/core/target_ranking_refs.inc").read_text() == refs
    print(f"Matched {len(cases) * timers} timers")
