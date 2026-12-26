#!/usr/bin/env python3
"""Generate item_pickup_refs.inc from level 1 timer pickups of item 264."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
probe, poke, loaded, menu, emit = (overlay[k] for k in ("probe", "poke", "loaded", "menu", "emit"))
archive = probe.app / "Data" / "RES.000"
setup = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu)
setup += menu["bind_archive_module"](2, 0) + menu["pointer"](0x200, (300, 240))
item = 0x5044a0 + 124 * 264
setup += "mov $264,%eax; mov $22,%edx; mov $142,%ebx; mov $0x4253ec,%esi; call *%esi;\n"
setup += poke(item + 4, 24 | (57 << 16), 4)
setup += "mov $264,%eax; mov $24,%edx; mov $57,%ebx; mov $0x425210,%esi; call *%esi;\n"
ranges = [(0x544188, 4), (0x4ea818 + 22, 4), (item, 124), (item - 47, 2), (item + 199, 2),
          (0x4f1f28 + 384 * 57 + 48, 2), (0x57a990, 0x4800), (0x4b271c, 6), (0x4da378, 360), (0x4da4e8, 8),
          (0x4ea818 + 39, 1), (0x4b264c, 1), (0x50451c + 18, 1), (0x4ea818 + 37, 1)]
tick = loaded["timer_tick"]() + "".join(emit(a, n) for a, n in ranges)
tick += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
tick += emit(loaded["PRESENTED_PIXELS"], 307200)
size = sum(n for _, n in ranges)
# Item, race, initial research, mission and inventory setup.
cases = [(13, r, 0, 0, 0) for r in range(4)]
cases += [(13, 0, 0xffffffff, 0, 0), (13, 3, 0xffff3fdf, 0, 0),
          (13, 0, 0xffffffef, 0, 0), (13, 0, 0xfffffffe, 0, 0), (13, 3, 0xffff3fff, 1, 0)]
cases += [(12, r, 0, 0, 0) for r in range(4)]
cases += [(12, 0, 0, 0, mode) for mode in (1, 2, 3)]
cases += [(6, 0, 0, 0, mode) for mode in range(4, 11)]
# A single available entry exposes the repeated indices from 0x455b46.
cases += [(12, 2, 0, 0, mode) for mode in range(11, 17)]
# Mode 17 leaves the seated bit set when the pickup command is sent.
cases += [(kind, 0, 0, 0, 17) for kind in (6, 12, 13)]
for kind, race, known, mission, mode in cases:
    body = setup + poke(item, kind, 1) + poke(0x544122, race, 1) + poke(0x544188, known, 4)
    body += poke(0x4b66e8, mission, 4)
    record, unit = 0x4b3c38 + 32 * 12, 0x4ea818
    if mode == 1:
        body += poke(record + 18, 0, 1)
    if mode == 2:
        body += "".join(poke(0x4b6314 + 9 * i, 0, 2) for i in range(6))
    if mode == 3:
        body += poke(unit + 39, 0x80, 1)
    if mode == 17:
        body += f"orb $48,{0x50451c+18}; orb $128,{unit+37}\n"
    if 11 <= mode <= 16:
        for i in range(6):
            if i != mode - 11:
                body += poke(0x4b6314 + 54 * race + 9 * i, 0, 2)
    if 4 <= mode <= 10:
        body += poke(unit + 22, 652, 2)
        if mode in (5, 6):
            body += poke(record, mode - 3, 1)
        if mode in (7, 8):
            body += poke(0x50451c, 32 if mode == 7 else 57, 1)
        if mode >= 9:
            body += poke(unit + 35, 1, 1)
        if mode == 10:
            body += poke(unit + 24, 652, 2)
    data = overlay["present"](body + tick * 2, archive)
    assert len(data) == 2 * (size + 4 + 307200)
    print(f"    {{{kind}, {race}, 0x{known:08x}, {mission}, {mode}, {{{{")
    for row, rng, pixels in struct.iter_unpack(f"<{size}sI307200s", data):
        learned, slot, second = struct.unpack_from("<IHH", row)
        if mode == 17:
            assert (learned, slot, second, row[9]) == (0, 0, 0, 6)
            assert row[-2] & 48 == 32 and not row[-1] & 128
        elif kind == 13 and known != 0xffffffff:
            assert (learned ^ known).bit_count() == 1 and slot == 0
        if kind == 13 and known == 0xffffffff:
            assert slot == 264 and learned == known
        if kind == 6 and mode != 17:
            assert slot == 652 and second == (0 if mode == 4 else 652 if mode == 10 else 264)
        if not any(row[8:132]):
            assert struct.unpack_from("<HH", row, 132) == (265, 263)
        print(f"        {{0x{zlib.crc32(row):08x}, 0x{rng:08x}, 0x{zlib.crc32(pixels):08x}}},")
    print("    }}},")
