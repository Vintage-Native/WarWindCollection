#!/usr/bin/env python3
"""Generate stop_construction.inc from prepared level 1 construction orders."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u, site = 0x50451c, 0x4ea818, 0x5044a0 + 124*671
cell = 0x4f1f28 + 384*55 + 2*24
ranges = [(t, 124), (u, 4), (u+12, 108), (site, 124), (0x544124, 32),
          (0x4b60ec, 8), (0x4b2640, 2), (0x4b264c, 1), (0x4b26d0, 2),
          (0x4b3ae4, 4), (0x5425b8, 6750), (0x57a990, 0x4800),
          (0x503f28, 7*32), (0x4e9800, 40*4)]
ranges += [(cell + 384*y - 8, 20) for y in range(-4, 6)]
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; mov $0xe9,%dx; rep outsb\n"
crc, output = loaded["install_crc"]()
for addr, size in [(loaded["MINIMAP"], 0x3000), (loaded["PRESENTED_PIXELS"], 307200)]:
    sample += f"mov $-1,%eax; mov ${addr},%esi; mov ${size},%ecx; mov ${crc},%ebx; call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for a, n in ranges)}sIII")
letters = "CIHWTAKGU"
for variant, letter in enumerate(letters + "CKCK"):
    body, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
    body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + poke(t, 14, 1)
    body += poke(0x544124, 10000, 4) + poke(0x544188, 0xffffffff, 4) + poke(0x544137, 0x10101, 4)
    body += poke(0x54414f, 1, 1) + poke(0x544134, 0x101, 2)
    # Enable A for the submenu only, then restore the level 1 mission index.
    body += poke(0x4b66e8, 3, 4) + key(0x100, ord("B"), 1) + poke(0x4b66e8, 0, 4) + tick
    if letter == "G":
        body += poke(cell, 0xf000f000, 4)
    body += o["menu"]["pointer"](0x200, (276, 204)) + key(0x100, ord(letter), 1) + tick*2
    point = 276 | (204 << 16)
    body += key(0x201, 1, point) + key(0x202, 0, point)
    early = variant in (9, 10)
    retained = variant >= 11
    stop = 1 if early else 32
    times = [1, 2, 3, 4, 8, 12, 16, 24, 32, 33, 34, 35, 36, 60, 100]
    if letter == "K" and not early and not retained:
        # Event 16 survives Stop. Slot 671 is reused before the event expires.
        times = [1, 8, 16, 24, 31, 32, 33, 34, 60, 100, 613, 614, 615, 616, 620]
    last = 0
    for timer in times:
        body += f"mov ${timer-last},%eax; 8: push %eax;\n" + tick + "pop %eax; dec %eax; jnz 8b\n" + sample
        if timer == stop:
            if retained:
                # Make the foundation occupied or the vehicle active before S.
                base, stride = (0x503f2a, 7) if letter == "C" else (0x4e9815, 40)
                body += f"movzwl {site+2},%eax; imul ${stride},%eax; movb $1,{base}(%eax)\n"
            body += key(0x100, ord("S"), 1) + sample
        last = timer
    times.insert(times.index(stop)+1, 0)
    data = o["present"](body, archive, level=level)
    assert len(data) == row.size * len(times)
    cost = [3000, 1750, 650, 2000, 1750, 2000, 1250, 1750, 2500][letters.index(letter)]
    for timer, (state, rng, minimap, pixels) in zip(times, row.iter_unpack(data)):
        target, = struct.unpack_from("<H", state, 126)
        balance, = struct.unpack_from("<I", state, 360)
        if timer == stop:
            assert state[137] == (70 + letters.index(letter)-6 if letter in "KGU" else 11 + letters.index(letter))
            assert target == (0 if early else 671) and balance == (10000 if early else 10000-cost)
        if timer == 0 or timer > stop:
            assert not target and not state[137]
            if timer >= 613:
                assert state[237] == 6
                assert bool(state[22] & 1) == (timer >= 614)
            else:
                assert bool(state[237]) == retained
            assert balance == (10000 if early else 10000-cost if retained else 10000-cost//2)
        print(f"    {{'{letter}', {timer}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{minimap:08x}, 0x{pixels:08x}}},")
