#!/usr/bin/env python3
"""Generate training_completion.inc for unit 441 leaving house 164 on level 4."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = o["loaded"], o["emit"], o["poke"]
tick = loaded["timer_tick"]()
t, u = 0x5044a0 + 124*441, 0x4ea7a0 + 120*45
ranges = [(t, 124), (u, 4), (u+12, 108), (0x5044a0 + 124*164, 124),
          (0x5440f8 + 2*257, 257), (0x4b3ae4, 4), (0x5425b8, 6750), (0x57a990, 0x4800)]
ranges += [(0x4f1f28 + 384*y + 48, 24) for y in range(96, 108)]
sample = "".join(emit(a, n) for a, n in ranges)
for link in (u+4, u+8):
    sample += f"mov {link},%eax; test %eax,%eax; jz 1f; mov (%eax),%eax\n"
    sample += "1: push %eax; mov %esp,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb; pop %eax\n"
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
sample += f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx; mov ${crc},%ebx; call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for _, n in ranges)+8}sII")
for state in (25, 26, 27, 28):
    body, archive, level, _ = o["camera_setup"](4, (320, 240), 0)
    body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n"
    body += poke(0x4b6e84, 4, 4) + f"again: {tick}\ncmpl $908,0x542530; jb again\n" + sample
    if state != 27:
        body += poke(u+21, state, 1)
    body += (tick + sample)*8
    data = o["present"](body, archive, level=level)
    assert len(data) == 9 * row.size
    for timer, (records, rng, pixels) in enumerate(row.iter_unpack(data), 908):
        records = bytearray(records)
        for offset in (49, 81):
            struct.pack_into("<I", records, offset, bool(struct.unpack_from("<I", records, offset)[0]))
        if timer == 908:
            assert records[0] == 23 and records[137] == 27
        if timer == 909:
            assert records[0] == 2*state-26 and records[137] == 4, (state, records[:12], records[137])
        print(f"    {{{state}, {timer}, 0x{zlib.crc32(records):08x}, 0x{rng:08x}, 0x{pixels:08x}}},")
