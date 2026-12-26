#!/usr/bin/env python3
"""Level 1. A queued detour loses its way back to the approach cell."""
import argparse
from pathlib import Path
import runpy
import struct

here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke, probe = (overlay[key] for key in ("loaded", "emit", "poke", "probe"))
opening, archive, level, _ = overlay["camera_setup"](1, (156, 132), 0)
opening += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
T, U, M = 0x5044a0, 0x4ea7a0, 0x4f1f28
t, u = T + 124, U + 120
timers = 8


def tile(x, y, value):
    # 0x416098 refreshes the unit map. EAX packed cell, plain RET.
    return (poke(M + 2 * (192 * y + x), value, 2) +
            f"mov ${(y << 16) | x},%eax; mov $0x416098,%esi; call *%esi\n")


def move(actor, x, y):
    # 0x48a684 mode in EAX, DX actor, BX command 0, CX target 0, stacked cell, RET 4.
    return (f"push ${y * 192 + x}; mov $1,%eax; mov ${actor},%edx; xor %ebx,%ebx;"
            "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi\n")


def prepare(side, case):
    body = opening + tile(24, 56, 0xe000) + tile(24, 55, 0xe000) + move(1, 24, 54)
    body += emit(0x5e1dc0, 4)
    # Close the eight cells around the first turn. The control leaves the
    # occupied approach open. Fixed cases put object 9 in the cell chain.
    for y in range(55, 58):
        for x in range(23 + side, 26 + side):
            if (x, y) == (24 + side, 56):
                continue
            word = 0xe000
            if (x, y) == (24, 57):
                word = 0xe001 if case else 0xf801
            if (x, y) == (24, 56) and case in (2, 4):
                word = 0xe009
            if (x, y) == (24 + 2 * side, 55) and case in (3, 4, 6, 9):
                word = 0xe009
            body += tile(x, y, word)
    if case in (5, 6, 8, 9):
        # Start the second unit walking on this side or the opposite side.
        x, y, dx = (24 + 2 * side, 57, side) if case < 8 else (24 - side, 55, -side)
        body += tile(22, 58, 0xf800) + poke(T + 2 * 124 + 4, x | (y << 16), 4)
        body += tile(x, y, 0xf802) + move(2, x + dx, y) + tile(x, y, 0xe002)
    if case == 7:
        body += tile(24 - side, 55, 0xe009)
    return body


fields = [(0x4b3ae4, 4), (0x57a990, 0x4800), (M, 0x12000)]
for actor, slot in ((1, 1), (2, 23)):
    unit = U + 120 * slot
    fields += [(T + 124 * actor, 38), (unit, 4), (unit + 12, 108)]
frame = loaded["timer_tick"]() + emit(0x6124a0, 1) + emit(0x612490, 4) + emit(u + 97, 8)
frame += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()


def checksum(regions):
    code = "mov $-1,%eax\n"
    for addr, size in regions:
        code += f"mov ${addr},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n"
    return code


frame += checksum(fields)
# Include the first and last route cells without comparing heap addresses.
for link in (u + 4, u + 8, U + 120 * 23 + 4, U + 120 * 23 + 8):
    frame += f"mov {link},%esi; test %esi,%esi; jz 1f; mov (%esi),%esi\n"
    frame += f"1: push %esi; mov %esp,%esi; mov $4,%ecx; mov ${crc},%ebx; call *%ebx; pop %esi\n"
frame += output + checksum(((0x5425a8, 4), (0x4b33ac, 12), (0x4c2de8, 0x1400))) + output
frame += checksum(((loaded["PRESENTED_PIXELS"], 307200),)) + output
record = struct.Struct("<B7I")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generate", type=Path)
    args = parser.parse_args()
    rows = []
    for side in (-1, 1):
        for case, expected in enumerate((0, 1, 2, 2, 2, 4, 4, 1, 1, 2)):
            body = prepare(side, case)
            body += f"mov ${timers},%eax\nagain: push %eax\n" + frame + "pop %eax; dec %eax; jnz again\n"
            data = overlay["present"](body, archive, level=level)
            assert len(data) == 4 + timers * record.size and int.from_bytes(data[:4], "little")
            rows.append(f"    {{{side}, {case}, {{")
            for tick, row in enumerate(record.iter_unpack(data[4:]), 1):
                status, visits, order, cell, rng, state, hit, pixels = row
                if tick == 1:
                    assert status == expected and visits == (1 if case else 3), (case, side, row)
                    if status == 2:
                        fixed = 192 * 56 + 24 if case in (2, 4) else 192 * 55 + 24 + 2 * side
                        assert (order, cell) == (11, fixed)
                    print(f"side {side}, case {case}, result {status}, order {order}, cell {cell}", flush=True)
                rows.append(f"        {{{status}, {visits}, {order}, {cell}, 0x{rng:08x}, 0x{state:08x}, "
                            f"0x{hit:08x}, 0x{pixels:08x}}},")
            rows.append("    }},")
    refs = "\n".join(rows) + "\n"
    if args.generate:
        args.generate.write_text(refs)
    else:
        assert (here.parents[1] / "source/ww1/core/turn_refs.inc").read_text() == refs
        print(f"Matched {20 * timers} timers")
