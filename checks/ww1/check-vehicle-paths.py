#!/usr/bin/env python3
"""Compare Level 1 vehicle paths, retries and the unit sharing the vehicle slot."""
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
opening, archive, level, _ = overlay["camera_setup"](1, (156, 132), 0)
opening += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
# Present two gameplay frames before issuing the command. The
# display stub has no Flip capture before the first timer.
opening += loaded["timer_tick"]() * 2
T, U, M = 0x5044a0, 0x4ea7a0, 0x4f1f28
t, c, u = T + 124 * 671, 0x4e9828, U + 120
call = loaded["call"]
timers = 40


def tile(x, y):
    # Refresh the cell and all three footprint maps. EAX packed cell, plain RET.
    body = poke(M + 2 * (y * 192 + x), 0xe000, 2)
    for ptr in (0x416098, 0x416150, 0x4165bc, 0x416a28):
        body += f"mov ${x + (y << 16)},%eax; mov ${ptr},%ecx; call *%ecx\n"
    return body


def command(actor, order, x, y):
    # Mode in EAX, DX subtype or vehicle, BX order, CX zero, stacked cell, RET 4.
    return (f"push ${y * 192 + x}; mov $1,%eax; mov ${actor},%edx; mov ${order},%ebx;"
            "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi\n")


def setup(subtype, case):
    water = subtype == 1
    x, y = (106, 66) if water else (28, 55)
    gx, gy = (106, 76) if water else (14 if case >= 4 else 20, 55)
    body = opening + command(subtype, 101, x, y)
    if case in (1, 2, 3):
        # A closed 2x2 departure or destination. In case 3 move
        # the real object 9 from (103,164) onto the east wall.
        cx, cy = (x, y) if case == 1 else (gx, gy)
        for dy in range(-1, 3):
            for dx in range(-1, 3):
                if dx in (-1, 2) or dy in (-1, 2):
                    body += tile(cx + dx, cy + dy)
        if case == 3:
            bx, by = gx + 2, gy
            body += call(0x4253ec, 9, 103, 164, 0) + poke(T + 9 * 124 + 4, bx | (by << 16), 4)
            body += call(0x425210, 9, bx, by, 0)
    barrier = ""
    if case >= 4:
        for i in range(-4, 2):
            barrier += tile(x + i, 71) if water else tile(21, y + i)
    if case == 4:
        body += barrier
    return body + command(671, 0, gx, gy), barrier if case == 5 else ""


# Observe the effective address of the order-11 write before executing it.
# Preserve flags and all registers across the displaced instruction.
patch = loaded["startup"]["poke_bytes"]
pc = 0x48446a
original = bytes(probe.memory[pc - probe.BASE:pc - probe.BASE + 11])
stub = probe.assemble("""
    push %ecx
    lea 0x4ea801(,%eax,8),%ecx
    mov %ecx,0x388700
    pop %ecx
""") + original + probe.assemble("push $0x484475; ret")
opening += patch(0x388500, stub) + patch(pc, b"\xe9" + struct.pack("<i", 0x388500 - pc - 5))
crc, output = loaded["install_crc"]()


def checksum(regions):
    code = "mov $-1,%eax\n"
    for addr, size in regions:
        code += f"mov ${addr},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code


fields = [(t, 38), (c, 4), (c + 12, 28), (T + 124, 38), (u, 4), (u + 12, 108),
          (T + 9 * 124, 38), (0x57f1ac, 3), (0x57f1a4, 4), (0x612498, 8),
          (0x4b3ae4, 4), (0x57a990, 0x4800), (M, 0x12000)]
sample = emit(0x388700, 4) + emit(c + 32, 4) + emit(u + 97, 8) + emit(u + 2, 2)
sample += emit(0x6124a0, 1) + emit(0x612490, 4) + emit(t + 4, 4)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
sample += checksum(fields)
# Compare the first request's payload and each list of waypoint cells.
sample += f"mov 0x5e1dc0,%esi; test %esi,%esi; jz 1f; mov $26,%ecx; mov ${crc},%ebx; call *%ebx\n1:\n"
for slot in (c, u):
    sample += f"""
        mov {slot + 4},%edx
    1:  test %edx,%edx
        jz 2f
        push %edx
        mov %edx,%esi
        mov $4,%ecx
        mov ${crc},%ebx
        call *%ebx
        pop %edx
        mov 8(%edx),%edx
        jmp 1b
    2:  mov {slot + 8},%esi
        test %esi,%esi
        jz 3f
        mov (%esi),%esi
    3:  push %esi
        mov %esp,%esi
        mov $4,%ecx
        mov ${crc},%ebx
        call *%ebx
        pop %esi
    """
sample += output + checksum(((0x5425a8, 4), (0x4b33ac, 12), (0x4c2de8, 0x1400))) + output
sample += checksum(((loaded["PRESENTED_PIXELS"], 307200),)) + output
frame = loaded["timer_tick"]() + sample
record = struct.Struct("<4IHB6I")
rows = []
for subtype in range(6):
    for case in range(6):
        body, barrier = setup(subtype, case)
        body += sample + "mov $2,%eax; 6: push %eax\n" + frame + "pop %eax; dec %eax; jnz 6b\n"
        body += barrier + f"mov ${timers - 2},%eax; 7: push %eax\n" + frame + "pop %eax; dec %eax; jnz 7b\n"
        raw = overlay["present"](body, archive, level=level)
        assert len(raw) == record.size * (timers + 1)
        rows.append(f"    {{{subtype}, {case}, {{")
        for tick, row in enumerate(record.iter_unpack(raw)):
            address, vehicle, order, cell, target, status, visits, position, rng, state, hit, pixels = row
            assert not vehicle, (subtype, case, tick, vehicle)
            if tick == 1:
                print(subtype, case, status, visits, hex(address), order, cell, flush=True)
                if case == 3:
                    assert (address, order, status) == (u + 97, 11, 2)
            if tick == 4 and case == 3:
                assert target == 9
            rows.append(f"        {{{order}, {cell}, {target}, {status}, {visits}, 0x{position:08x}, "
                        f"0x{rng:08x}, 0x{state:08x}, 0x{hit:08x}, 0x{pixels:08x}}},")
        rows.append("    }},")
refs = "\n".join(rows) + "\n"
if args.generate:
    args.generate.write_text(refs)
else:
    assert (here.parents[1] / "source/ww1/core/vehicle_path_refs.inc").read_text() == refs
    print(f"Matched {36 * (timers + 1)} samples")
