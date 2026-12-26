#!/usr/bin/env python3
"""Emit build_command_refs.inc from level 1 B and construction submenu keys."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
# Restore 0x41af08 and swap the two pages at Flip so preview and cursor
# changes after the second key use the page submitted at the first timer.
setup, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
setup += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
observe = "".join(emit(a, n) for a, n in [(0x4b60ec, 36), (0x4b6156, 2), (0x4b6168, 12),
    (0x4b2748, 4), (0x544070, 4), (0x4c2db0, 16), (0x4da378, 360), (0x4da4e8, 8)])
frame = loaded["timer_tick"]() + observe + emit(loaded["PRESENTED_PIXELS"], 307200)
key = loaded["click_message"]
for race, sub, funds, letter in [(0, 14, 10000, 'B'), (1, 24, 10000, 'D'), (2, 34, 10000, 'N'),
                                 (3, 44, 10000, 'B'), (2, 57, 10000, 'D'), (0, 14, 0, ''),
                                 (1, 24, 10000, 'G'), (2, 34, 10000, 'G'), (3, 44, 10000, 'G')]:
    body = setup + poke(0x50451c, sub, 1) + poke(0x544122, race, 1) + poke(0x544124, funds, 4)
    body += poke(0x544188, 0xffffffff, 4) + poke(0x544137, 0x10101, 4)
    body += key(0x100, ord('B'), 1) + observe + frame
    if letter:
        body += key(0x100, ord(letter), 1)
    body += observe + frame * 2
    data = o["present"](body, archive, level=level)
    print(f"    {{{race}, {sub}, {funds}, {ord(letter) if letter else 0}, {{{{")
    for tick in (False, True, False, True, True):
        state, data = data[:442], data[442:]
        pixels = 0
        if tick:
            pixels = zlib.crc32(data[:307200])
            data = data[307200:]
        cmd, mode = struct.unpack_from('<HH', state)
        print(f"        {{{cmd}, {mode}, 0x{zlib.crc32(state):08x}, 0x{pixels:08x}}},")
    assert not data
    print("    }}},")
