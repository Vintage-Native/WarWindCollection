#!/usr/bin/env python3
"""Level 22 tile previews, release order and worker arrival at an occupied site."""
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
overlay = runpy.run_path(str(here / "check-command-overlay.py"))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
mouse = loaded["click_message"]
tick = loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
worker = 0x5044a0 + 124 * 3
unit = 0x4ea7a0 + 120 * 2
first = 0x5044a0 + 124 * 87
cell = 0x4f1f28 + 2 * (91 + 192 * 133)


def obstacle(subtype):
    sprite = (0x800100b5, 0x800100b7, 0x800100b6, 0x80010108, 0x80010109)[subtype]
    initial = 60 if subtype in (1, 2) else 0
    # 0x426b34 (AL subtype, DL kind, BX value, RET), then
    # 0x425210 (AX thing, DX column, BX row, RET).
    return (f"mov ${subtype},%eax; mov $5,%edx; mov ${initial},%ebx; mov $0x426b34,%esi; call *%esi\n"
            + poke(first+4, 91 | 133 << 16, 4) + poke(first+10, sprite, 4)
            + poke(first+24, int(subtype != 0), 1)
            + "mov $87,%eax; mov $91,%edx; mov $133,%ebx; mov $0x425210,%esi; call *%esi\n")


def replay(key, subtype, phase, marked):
    body, archive, level, front = overlay["camera_setup"](22, (228, 300))
    # Run the startup speed calculation used by the SDL launcher.
    body += loaded["call"](0x46c6a4, 0, 0, 0, 0)
    builder = 228 | 300 << 16
    target = 228 | 84 << 16
    body += tick*2 + mouse(0x201, 1, builder) + mouse(0x202, 0, builder)
    if key == "P":
        body += poke(worker, 44, 1)
    for char in "BC":
        body += mouse(0x100, ord(char), 1) + tick
    body += mouse(0x100, ord(key), 1)
    body += mouse(0x200, 0, builder) + tick + mouse(0x200, 0, 156 | 348 << 16) + tick
    if phase == 1:
        body += obstacle(subtype)

    ranges = [(0x4b60ec,4), (0x4b2748,4), (0x544072,2), (0x4b2640,2),
              (0x544124,4), (worker+4,24), (unit+20,22), (unit+84,4),
              (unit+97,8), (cell,2), (first,28), (first+124,28),
              (0x4b3ae4,4), (0x542530,4)]
    sample = "".join(emit(a, n) for a, n in ranges)
    sample += f"mov $-1,%eax;mov {front},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx;\n" + output
    body += mouse(0x200, 0, target) + tick + sample
    body += mouse(0x201, 1, target)
    if phase == 2:
        body += obstacle(subtype)
    if marked:
        body += f"orb $4,{worker+16}; orb $16,{worker+18}; orb $128,{unit+37}\n"
    body += sample + mouse(0x202, 0, target) + sample
    steps = (1, 45, 46, 47, 48, 49, 50, 51, 52, 71, 72, 73, 111, 112, 113)
    previous = 0
    for step in steps:
        body += f"mov ${step-previous},%eax;7:push %eax\n" + tick + "pop %eax;dec %eax;jnz 7b\n" + sample
        previous = step
    data = overlay["present"](body, archive, level=level)
    stride = sum(n for _, n in ranges) + 4
    assert len(data) == stride * (3 + len(steps)), (len(data), stride)
    print("    {'%s', %d, %d, %s, {" % (key, subtype, phase, str(marked).lower()))
    order = {"S":75, "O":76, "R":78, "P":77}[key]
    blocked = phase == 1 and subtype in ((1, 2) if key in "SO" else (1, 3, 4))
    paid = not phase or subtype in ((3, 4) if key in "SO" else (0, 2))
    price = {"S":50, "O":100, "R":50, "P":75}[key]
    for step, offset in zip((-2, -1, 0, *steps), range(0, len(data), stride)):
        state = data[offset:offset+stride-4]
        pixels, = struct.unpack_from("<I", data, offset+stride-4)
        command, mode, preview, color, selected, cash = struct.unpack_from("<HHIHHI", state)
        site, = struct.unpack_from("<H", state, 74)
        flags = (state[28] & 4, state[30] & 16, state[57] & 128)
        if step in (-2, -1):
            assert (command, mode, color, selected) == (order, 10 if key in "SO" else 11,
                                                          10 if blocked else 77, 3)
        if step == 0:
            assert (command, mode, preview, state[41]) == ((order, 1, 0, 0) if blocked else (0, 1, 0, order))
        if step == 50:
            assert (cash, state[41]) == ((1500-price, order) if paid else (1500, 0))
        if paid and step == (72 if key in "SR" else 112):
            assert site & 0x7ff == (88 if phase else 87)
        if (phase == 1 and step == -2) or (phase == 2 and step == -1):
            assert site & 0x7ff == 87 and state[76] == subtype, (key,subtype,phase,step,site,state[76])
        if step == -1 and marked:
            assert flags == (4,16,128)
        if step == 0 and marked:
            assert flags == (0,0,0), (key, subtype, phase, flags)
        print(f"        {{{step}, {zlib.crc32(state):#010x}, {pixels:#010x}}},")
    print("    }},", flush=True)


for key in "SORP":
    replay(key, 0, 0, True)
    for subtype in range(5):
        replay(key, subtype, 1, True)
        replay(key, subtype, 2, False)
