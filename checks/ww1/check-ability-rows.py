#!/usr/bin/env python3
"""Generate Level 1 L or C command rows, hover and right click."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

parser = argparse.ArgumentParser()
parser.add_argument("--spells", action="store_true")
spells = parser.parse_args().spells

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
# Swap pages at Flip so the hover uses the page submitted after the key.
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
key = loaded["click_message"]
observe = "".join(emit(a, n) for a, n in [
    (0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12), (0x4b2640, 2),
    (0x4b274c, 2), (0x4b264c, 1), (0x4ea818 + 39, 2), (0x4b271c, 12)])
frame = loaded["timer_tick"]() + observe + emit(loaded["PRESENTED_PIXELS"], 307200)
seen = set()
for race, width in enumerate((5, 4, 6, 5)):
    cases = [(21 + 10*race, flags, 1) for flags in range(1 << width)]
    cases.append((20 + 10*race, 0, 0))
    if spells:
        cases = [(21 + 10*race, flags, mana) for flags, mana in
                 [(1 << i, 30) for i in range(width)] +
                 [(255, 30), (0, 30), (1, 0), (0x80, 30)]]
    for sub, flags, extra in cases:
        body = setup + poke(0x50451c, sub, 1) + poke(0x544122, race, 1)
        body += poke(0x544188, 0xffffffff, 4) + poke(0x544139, 1, 1)
        body += poke(0x4ea818 + 18 if spells else 0x544174, extra, 1) + poke(0x4ea818 + 39, flags, 1)
        body += key(0x100, ord("C" if spells else "L"), 1) + observe + frame
        body += key(0x200, 0, 340 | (264 << 16)) + frame
        body += key(0x204, 2, 340 | (264 << 16)) + key(0x205, 0, 340 | (264 << 16)) + observe + frame
        data = o["present"](body, archive, level=level)
        print(f"    {{{race}, {sub}, {flags}, {extra}, {{{{")
        for i in range(5):
            state, data = data[:69], data[69:]
            if spells and i == 0:
                assert (state[2] == 2) == bool(flags and extra), (race, flags, extra, state.hex())
            if i == 0 and state[2] == 2:
                group, mask, _, count = struct.unpack_from("<HIHH", state, 22)
                assert group == (2 if spells else 5) and count == mask.bit_count()
                if spells:
                    assert mask == (flags & ((1 << width) - 1)) << (0, 5, 9, 15)[race]
                if sub % 10 == 1:
                    seen.add(mask)
            pixels = 0
            if i in (1, 2, 4):
                pixels, data = zlib.crc32(data[:307200]), data[307200:]
            print(f"        {{0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
        assert not data
        print("    }}},", flush=True)

assert len(seen) == (25 if spells else 140), len(seen)
