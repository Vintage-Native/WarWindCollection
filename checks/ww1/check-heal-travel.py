#!/usr/bin/env python3
"""Generate heal_travel.inc from level 7 without moving units by hand."""
from pathlib import Path
import runpy
import struct
import zlib

heal = runpy.run_path(str(Path(__file__).with_name("check-heal-command.py")))
sample, row = heal["capture"]((21, 38))
click, mouse, tick = (heal[key] for key in ("click", "mouse", "tick"))


def advance(count):
    return f"mov ${count},%eax;8:push %eax\n" + tick + sample + "pop %eax;dec %eax;jnz 8b\n"


for case in (5, 6):
    body = heal["setup"] + advance(2) + click(276, 132) + advance(1)
    if case == 5:
        body += heal["overlay"]["poke"](0x4ea7a0 + 120*20 + 16, 47, 2)
        body += click(600, 198) + advance(210)
    else:
        body += click(591, 199) + advance(1) + click(156, 180) + advance(1)
        body += heal["overlay"]["poke"](0x4ea7a0 + 120*38 + 16, 37, 2)
        body += click(596, 177) + advance(542)
    point = 615 | (175 << 16)
    body += click(615, 175) + mouse(0x204, 2, point) + mouse(0x205, 0, point)
    body += advance(188 if case == 5 else 215) + click(252, 252) + advance(26)
    body += mouse(0x100, ord("T"), 1) + advance(65)
    data = heal["overlay"]["present"](body, heal["archive"], level=heal["level"])
    assert len(data) == row.size * (492 if case == 5 else 853)
    for index, (state, rng, maps, pixels) in enumerate(row.iter_unpack(data)):
        timer = index + 2
        if case == 5 and timer == 429:
            assert (state[37], state[39], state[103], state[98]) == (170, 81, 0, 47)
        if case == 6 and 777 <= timer <= 837:
            assert (state[206], state[208]) == (170, 80 - min(2, (timer-777)//6))
            payments = max(0, (timer-789)//16)
            assert state[272] == (95 if 790 <= timer < 837 else 0)
            assert state[267] == 37 + payments
            assert struct.unpack_from("<I", state, 475)[0] == 73000 - 2*payments
        print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{maps:08x}, 0x{pixels:08x}}},")
