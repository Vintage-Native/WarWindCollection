#!/usr/bin/env python3
"""Level 7 player move past neutral 212. Generate player_reveal.inc."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[key] for key in ("loaded", "emit", "poke"))
body, archive, level, _ = overlay["camera_setup"](7, (156, 132), 0)
tick = loaded["timer_tick"]()
body += "mov $0x80010002,%eax; mov $0x412ea8,%esi; call *%esi\n" + tick
actor, neutral = (0x5044a0 + 124 * i for i in (9, 212))
# Commit a step before selection. Leave the fog and exploration tables untouched.
body += f"""
    push ${104 + 127 * 65536}
    mov %esp,%ebx
    mov ${actor + 4},%edx
    mov $9,%eax
    mov $0x42e140,%esi
    call *%esi
    add $4,%esp
"""
body += poke(0x5440e5, 102, 1) + poke(0x5440e4, 118, 1)
ranges = [(actor+4, 6), (neutral+4, 6), (0x5425a8, 4), (0x4ea7a0+120*20+84, 4),
          (0x545190, 0x480), (0x556410, 0x480), (0x4c2de8, 0x1400)]
sample = "".join(emit(addr, size) for addr, size in ranges)
sample += emit(loaded["MINIMAP"], 0x3000)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb\n"
sample += emit(loaded["PRESENTED_PIXELS"], 307200)
mouse = loaded["click_message"]
for timer in range(2, 6):
    if timer in (4, 5):
        pos = (60 if timer == 4 else 276) | (228 << 16)
        body += mouse(0x200, 0, pos) + mouse(0x201, 1, pos) + mouse(0x202, 0, pos)
    body += tick + sample
body += "mov $51,%eax; 8:push %eax\n" + tick + sample + "pop %eax; dec %eax; jnz 8b\n"
raw = overlay["present"](body, archive, level=level)
row = struct.Struct(f"<{sum(n for _, n in ranges)}s12288sI307200s")
assert len(raw) == 55 * row.size
for timer, (state, minimap, rng, frame) in enumerate(row.iter_unpack(raw), 2):
    sprites = struct.unpack_from("<I", state, 12)[0]
    if timer in (22, 23, 38, 39, 49, 50):
        assert sprites == (3 if timer in (23, 39, 49) else 2)
    print(f"    {{{timer}, 0x{zlib.crc32(state):08x}, 0x{zlib.crc32(minimap):08x}, "
          f"0x{rng:08x}, 0x{zlib.crc32(frame):08x}}},")
