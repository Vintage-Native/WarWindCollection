#!/usr/bin/env python3
"""Generate house_spell_refs.inc from Level 1 command 56, including the packed AI destination."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
poke, emit, probe, loaded = (o[k] for k in ("poke", "emit", "probe", "loaded"))
tick = loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
# 0x49433d calls 0x48a684. Preserve its return address and the stacked cell.
setup += poke(0x49433e, 0x386c00-0x494342, 4) + poke(0x388800, 0, 4)
setup += loaded["startup"]["poke_bytes"](0x386c00, probe.assemble("""
    push %eax
    mov 8(%esp),%eax
    mov %eax,0x388800
    pop %eax
    push $0x48a684
    ret
"""))
ranges = [(u, 4), (u+12, 108), (t, 41), (0x503f28+7, 14), (0x5044a0+49*124, 248),
          (0x5440f8+34, 223), (0x5440f8+514, 257), (0x4b26d0, 2), (0x4b3ae4, 4),
          (0x5425b8, 9*64), (0x5044a0+671*124, 58*124), (0x4b264c, 1)]
sample = "".join(emit(a, n) for a, n in ranges)
size = sum(n for a, n in ranges)
frame = emit(loaded["PRESENTED_PIXELS"], 307200)
for x, second, row, mana in [(27, 0, 0, 35), (27, 30, 57, 35), (27, 31, 57, 35),
                             (27, 30, 60, 35), (27, 30, 57, 34), (33, 0, 0, 35), (34, 0, 0, 35)]:
    body = setup + poke(t, 31, 1) + poke(u+39, 2, 1) + poke(u+18, mana, 1)
    for i, col, y in [(49, x, 57), (50, second, row)]:
        if not col:
            continue
        body += f"mov ${i},%eax;mov $0x44a778,%esi;call *%esi\n"
        body += poke(0x5044a4+124*i, col | (y << 16), 4)
        body += f"mov ${i},%eax;mov ${col},%edx;mov ${y},%ebx;mov $0x44b99c,%esi;call *%esi\n"
    body += "mov $1,%eax;mov $49,%edx;mov $0x493f48,%esi;call *%esi;mov %eax,0x388804\n"
    body += emit(0x388800, 8) + sample
    stops = (1, 2, 8, 16, 40, 79, 80, 81, 96)
    at = 0
    for stop in stops:
        body += f"mov ${stop-at},%eax;8:push %eax\n" + tick + "pop %eax;dec %eax;jnz 8b\n"
        body += sample + frame
        at = stop
    data = memoryview(o["present"](body, archive, level=level, timeout=240))
    cell, result = struct.unpack_from("<II", data)
    data = data[8:]
    print(f"    {{{x}, {second}, {row}, {mana}, {cell}, {result}, {{")
    for stop in (0, *stops):
        state, data = data[:size], data[size:]
        # Shared heap links at Thing +49 and +81 have process-specific addresses.
        state = bytearray(state)
        for i in range(size - 1 - 58*124, size - 1, 124):
            for offset in (i+49, i+81):
                struct.pack_into("<I", state, offset, bool(struct.unpack_from("<I", state, offset)[0]))
        pixels = 0
        if stop:
            pixels, data = zlib.crc32(data[:307200]), data[307200:]
        print(f"        {{{stop}, 0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }},", flush=True)
