#!/usr/bin/env python3
"""Compare death frames of neutral units from Levels 1, 8 and 7."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
call, tick = loaded["call"], loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
cases = (
    # Level, source, victim, unit slot, column, row, subtype.
    (1, 1, 286, 49, 42, 36, 5),
    (8, 17, 710, 35, 51, 100, 4),
    (7, 2, 135, 131, 162, 136, 2),
    (1, 1, 294, 57, 23, 12, 5),
    (1, 1, 301, 64, 142, 189, 5),
)
for variant, (mission, source, victim, slot, x, y, subtype) in enumerate(cases):
    t, u = 0x5044a0 + 124 * victim, 0x4ea7a0 + 120 * slot
    body, archive, level, _ = overlay["camera_setup"](mission, (156,132), (mission - 1) // 7)
    body += call(0x412ea8, 0x80010002, 0, 0, 0) + tick * 2
    body += poke(0x5440e5, x - 10, 1) + poke(0x5440e4, min(170, y - 8), 1) + poke(0x4b266d, 1, 1)
    for line in range(y // 2 - 2, min(96, y // 2 + 3)):
        body += poke(0x545190 + 12 * line + 4 * (x // 64), 0, 4)
    fields = [(t, 38), (t + 71, 10), (u, 4), (u + 12, 108), (0x542530, 4),
              (0x4b264c, 1), (0x4b3ae4, 4), (0x5425b8, 0x1a5e),
              (0x5440f8, 257), (0x4f1f28 + 2 * (192 * y + x), 2)]
    fields.append((0x4b4800, 2))
    if mission == 1:
        fields.extend((0x5044a0 + 124 * i + 53, 2) for i in range(286, 302))
    size = sum(n for _, n in fields)
    snap = "".join(emit(a, n) for a, n in fields)
    snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    for address, length in ((0x57a990, 0x4800), (loaded["PRESENTED_PIXELS"], 307200)):
        snap += (f"mov $-1,%eax;mov ${address},%esi;mov ${length},%ecx;"
                 f"mov ${crc},%ebx;call *%ebx\n") + output
    body += tick + snap
    # AX source, DX target, BX signed damage, CL zero, plain RET.
    body += call(0x45aa4c, source, victim, 0xfc18, 0) + snap
    body += "mov $32,%eax\n7: push %eax\n" + tick + snap + "pop %eax;dec %eax;jnz 7b\n"
    raw = overlay["present"](body, archive, level=level)
    record = struct.Struct(f"<{size}s3I")
    assert len(raw) == record.size * 34
    # Unit 301's turn is one timer earlier than 286 and 294.
    removed = 23 if victim == 301 else 24
    for index, (state, rng, maps, frame) in enumerate(record.iter_unpack(raw)):
        # Unit +12 starts after 48 thing bytes and the first four unit bytes.
        tail = state[52:]
        hp, = struct.unpack_from("<H", tail, 4)
        action = tail[9]
        if index == 0:
            assert tuple(state[:2]) == (subtype, 2) and state[24] == 0 and hp > 0
            assert struct.unpack_from("<3H", state, 2) == (slot, x, y)
        elif index == 1:
            assert hp == 0 and action == 2
        if subtype == 2:
            if index == 29:
                assert state[1] == 2 and hp == 500 and action == 81
        elif index == removed - 12:
            assert action == 3 and state[8] == 0
        elif index == removed:
            assert state[1] == 0
        if mission == 1:
            links = struct.unpack("<17H", state[-34:])
            chain = []
            current = links[0]
            while current:
                assert 286 <= current <= 301 and current not in chain
                chain.append(current)
                current = links[current - 285]
            assert chain == [i for i in range(301, 285, -1) if index < removed or i != victim]
        print(f"    {{{variant}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, "
              f"0x{maps:08x}, 0x{frame:08x}}},")
