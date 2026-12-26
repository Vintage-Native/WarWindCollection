#!/usr/bin/env python3
"""Neutral unit and Level 64 stationary kind 8 selection controls."""
from pathlib import Path
import runpy
import struct
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, emit, poke = (overlay[k] for k in ("loaded", "emit", "poke"))
call, tick = loaded["call"], loaded["timer_tick"]()
crc, output = loaded["install_crc"]()
cases = (
    # Level, source, target, slot, column, row, damage, lethal, owner and HP overrides.
    (1, 1, 286, 49, 42, 36, 0, False, 0, 0),
    (8, 17, 710, 35, 51, 100, 0, False, 0, 0),
    (7, 2, 135, 131, 162, 136, 0, False, 0, 0),
    (1, 1, 286, 49, 42, 36, 40, False, 0, 0),
    (7, 2, 135, 131, 162, 136, 499, False, 0, 0),
    (1, 1, 286, 49, 42, 36, 0, True, 0, 0),
    (64, 0, 253, 16, 92, 109, 0, False, 0, 0),
    (64, 0, 266, 61, 91, 107, 0, False, 0, 0),
    (64, 0, 253, 16, 92, 109, 0, False, 0, 40),
    (64, 0, 266, 61, 91, 107, 0, False, 0, 1),
    (64, 0, 253, 16, 92, 109, 0, False, 1, 0),
    (64, 0, 266, 61, 91, 107, 0, False, 9, 0),
    (64, 0, 266, 61, 91, 107, 0, False, 10, 0),
    (64, 0, 253, 16, 92, 109, 0, False, 1, 0),
    (1, 0, 1, 1, 24, 57, 0, False, 0, 0),
)
for variant, (mission, source, victim, slot, x, y, damage, lethal, owner, health) in enumerate(cases):
    t, u = 0x5044a0 + 124 * victim, 0x4ea7a0 + 120 * slot
    body, archive, level, front = overlay["camera_setup"](mission, (156,132), 1 if mission == 64 else (mission - 1) // 7)
    body += call(0x412ea8, 0x80010002, 0, 0, 0) + tick * 2
    body += poke(0x5440e5, x - 10, 1) + poke(0x5440e4, min(170, y - 8), 1) + poke(0x4b266d, 1, 1)
    for line in range(y // 2 - 2, min(96, y // 2 + 3)):
        body += poke(0x545190 + 12 * line + 4 * (x // 64), 0, 4)
    if damage:
        body += call(0x45aa4c, source, victim, -damage & 0xffff, 0)
    if owner:
        body += poke(t + 24, owner, 1)
    if health:
        body += poke(u + 16, health, 2)
    # The neutral animation counter is subtype-specific. Stationary
    # selections instead exercise the owner-specific hint and its timer.
    detail = (0x4b271c, 12) if mission == 64 or victim == 1 else (0x4b33d1 + {1: 5, 8: 4, 7: 2}[mission], 1)
    fields = ((0x4b2640, 2), (0x4b274c, 2), (t+16, 1), (u+16, 2), (u+21, 1),
              (0x4b264c, 1), (0x4b2658, 1), (0x4b2704, 4), (0x4b33c8, 4), (0x4b33f8, 4),
              detail, (0x556980, 4), (0x542530, 4), (t, 38), (t+67, 4),
              (u+12, 108), (0x4b60ec, 6), (0x4b2744, 4))
    denied = variant >= 13
    if denied:
        fields += ((0x4da4e8, 8), (0x4da378, 360))
    snap = "".join(emit(a, n) for a, n in fields)
    snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
    for page in (front, loaded["FRAME_SCREEN"] + 0xc04):
        snap += f"mov $-1,%eax;mov {page},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
    snap += f"mov {front},%esi;add ${378*640+531},%esi;mov $95,%ecx;mov $0xe9,%dx;rep outsb\n"
    hit, empty = 256 | (208 << 16), 124 | (96 << 16)
    mouse = loaded["click_message"]
    body += tick * 2 + snap
    for step in (mouse(0x200, 0, hit), mouse(0x201, 1, hit), tick, mouse(0x202, 0, hit), tick, tick):
        body += step + snap
    if lethal:
        body += call(0x45aa4c, source, victim, 0xfc18, 0)
    # Owner 10 gets a second left click with focus already set.
    again = (mouse(0x201, 1, hit), mouse(0x202, 0, hit)) if owner == 10 else (
             mouse(0x204, 2, hit), mouse(0x205, 0, hit))
    # Set the command-row exclusion flag on the same target just before the right click.
    if denied:
        again = (f"orb $2,{t+22}\n" + again[0], again[1])
    for step in (tick, *again, tick, mouse(0x200, 0, empty),
                 mouse(0x204, 2, empty), mouse(0x205, 0, empty), tick, tick):
        body += step + snap
    raw = overlay["present"](body, archive, level=level)
    record = struct.Struct(f"<{sum(n for _, n in fields)}s3I95s")
    assert len(raw) == record.size * 16
    for index, (state, rng, a, b, gauge) in enumerate(record.iter_unpack(raw)):
        head, focus, flags, hp, action = struct.unpack_from("<HHBHB", state)
        width = len(gauge) - len(gauge.lstrip(b"\x5d"))
        selected = mission != 8 and 4 <= index < (7 if lethal else 13)
        assert head == focus == (victim if selected else 0)
        assert bool(flags & 1) == selected
        if lethal and index >= 7:
            assert hp == 0 and action == 2
        drawn = mission != 8 and 5 <= index < (7 if lethal else 14)
        if denied:
            assert not (flags & 4)
            if index in (8, 9, 10):
                duration, = struct.unpack_from("<H", state, len(state) - 368)
                assert duration == (0, 160, 159)[index - 8]
        if mission == 64:
            assert hp == (health or 80)
            assert bool(flags & 4) == (owner == 1 and not denied and 9 <= index < 13)
            if owner in (9, 10) and index in (4, 9):
                hint, duration = struct.unpack_from("<IH", state, 22)
                assert hint == 0x800003b6 and duration == (160 if index == 4 else 158)
        widths = (95, 0, 95, 48, 1, 95, 95, 95, 48, 1, 95, 95, 95, 95, 95)
        assert width == (widths[variant] if drawn else 0)
        print(f"    {{{variant}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{a:08x}, 0x{b:08x}}},")
