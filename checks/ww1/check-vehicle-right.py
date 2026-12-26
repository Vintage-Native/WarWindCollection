#!/usr/bin/env python3
"""Level 1 right-click on neutral and occupied vehicles, then on empty ground."""
from pathlib import Path
import runpy
import struct
import sys
import zlib

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
loaded, poke, emit = (overlay[k] for k in ("loaded", "poke", "emit"))
opening, archive, level, front = overlay["camera_setup"](1, (260, 252), 0)
tick, mouse = loaded["timer_tick"](), loaded["click_message"]
opening += loaded["call"](0x412ea8, 0x80010002, 0, 0, 0)
crc, output = loaded["install_crc"]()

t, c = 0x5044a0 + 124 * 671, 0x4e9828
# Omit route pointers, compare the two screen pages even between timers.
fields = ((0x4b2640, 2), (0x4b274c, 2), (t+16, 1), (t+24, 1), (c+12, 2), (c+20, 5),
          (0x4b60ee, 2), (0x4b60f6, 4), (0x4b6168, 2), (0x4da4e8, 8), (0x4da378, 360),
          (0x4b60ec, 8), (0x4b60f4, 28),
          (0x4b264c, 1), (0x4b2658, 1), (0x4b2704, 4), (0x4b271c, 12), (0x4b2744, 4),
          (0x4b33c4, 8), (0x4b33f8, 4), (0x542530, 4), (0x556980, 4), (t, 124), (c, 40),
          (0x50451c, 124), (0x4ea818, 4), (0x4ea824, 108), (0x544199, 8), (0x544124, 4),
          (0x4b276e, 1), (0x4b60fe, 2))
orders = "--orders" in sys.argv
extra = ""
if orders:
    # Compare the contents of both route nodes instead of their addresses.
    fields = tuple(pair for pair in fields if pair != (c, 40))
    fields += ((c, 4), (c+12, 28), (0x4b2659, 5), (0x4b33b8, 4), (0x5424b8, 4),
               (0x4b616a, 8), (0x4c2c2d, 4))
    for link in (c + 4, c + 8):
        extra += f"mov {link},%eax;test %eax,%eax;jz 1f;mov (%eax),%eax\n"
        extra += "1:push %eax;mov %esp,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb;pop %eax\n"
    extra += f"mov $-1,%eax;mov $0x57a990,%esi;mov $0x4800,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
snap = "".join(emit(a, n) for a, n in fields) + extra
snap += "mov $0x49a7c2,%esi;call *%esi;mov %eax,%esi;mov $4,%ecx;mov $0xe9,%dx;rep outsb\n"
for page in (front, loaded["FRAME_SCREEN"] + 0xc04):
    snap += f"mov $-1,%eax;mov {page},%esi;mov $307200,%ecx;mov ${crc},%ebx;call *%ebx\n" + output
row = struct.Struct(f"<{sum(n for _, n in fields) + (12 if orders else 0)}s3I")
vehicle, leader, empty = 396 | (192 << 16), 276 | (264 << 16), 125 | (40 << 16)


def click(point):
    return mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point)


def command_cases():
    # Move, attack and unload at the same clear location for subtypes 0–2.
    # Then compare M and A on a sprite at a different location.
    # Cases 11 and 12 compare explicit M with a regular click on terrain 0x800.
    for case in range(13):
        subtype = case // 3 if case < 9 else 0
        key = "M" if case == 11 else "MAU"[case % 3]
        body = opening + tick * 2
        body += (f"push $10588;mov $1,%eax;mov ${subtype},%edx;mov $101,%ebx;"
                 "xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n")
        body += click(leader) + tick * 2 + click(vehicle) + tick * 25
        if case == 12:
            body += click(vehicle) + tick
            command = mouse(0x200, 0, vehicle)
        else:
            body += mouse(0x200, 0, vehicle) + mouse(0x204, 2, vehicle) + mouse(0x205, 0, vehicle) + tick
            command = mouse(0x100, ord(key), 1)
        point = (348 | (168 << 16)) if case < 9 else (245 | (275 << 16))
        if case >= 11:
            point = 372 | (132 << 16)
        events = ("", command, tick, mouse(0x200, 0, point),
                  mouse(0x201, 1, point), mouse(0x202, 0, point)) + (tick,) * 36
        raw = overlay["present"](body + "".join(action + snap for action in events), archive, level=level)
        assert len(raw) == len(events) * row.size
        for index, (state, rng, a, b) in enumerate(row.iter_unpack(raw)):
            head, focus, flags, owner, rider, action, hp, saved, mode, bits, depth = struct.unpack_from(
                "<HHBBHBB2xBHIH", state)
            if index <= 5:
                assert head == focus == 671 and rider == owner == 1
                assert bool(flags & 4) == (case != 12 and index == 0)
                assert mode == (1 if case == 12 or index == 5 else 2 if index == 0 else 5)
                assert depth == (case != 12 and index == 0)
            if index == 5:
                assert action == (18 if key == "U" else {10: 1, 12: 7}.get(case, 0))
            if index == 41 and case < 9:
                assert rider == (key != "U") and not action
            print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{a:08x}, 0x{b:08x}}},",
                  flush=True)


if orders:
    command_cases()
    sys.exit()


for case in range(12):
    subtype = 2 if case == 11 else case % 4
    body = opening + (poke(0x544124, 100, 4) if subtype == 3 else "") + tick * 2
    body += (f"push $10588;mov $1,%eax;mov ${subtype},%edx;mov $101,%ebx;"
             "xor %ecx,%ecx;mov $0x48a684,%esi;call *%esi\n")
    if case >= 4:
        body += click(leader)
    body += tick * 2
    if case >= 4:
        body += click(vehicle) + tick * 24
    if case != 8:
        body += click(vehicle)
    body += tick
    # Case 9 releases on empty ground before opening a command row.
    # Give the row a nonzero offset to distinguish reuse (Shift) from
    # rebuilding it (no Shift). Supply the key through GetKeyState.
    first = vehicle if case != 9 else empty
    second = poke(0x4b60fe, 1, 2) if case >= 10 else ""
    if case == 10:
        second += poke(0x388604, 0x8000, 4)
    clear = poke(0x388604, 0, 4) if case == 10 else ""
    events = ("", mouse(0x200, 0, first), mouse(0x204, 2, first), mouse(0x205, 0, first),
              tick, tick, second + mouse(0x204, 2, first), mouse(0x205, 0, first), tick,
              clear + mouse(0x200, 0, empty), mouse(0x204, 2, empty), mouse(0x205, 0, empty), tick, tick)
    raw = overlay["present"](body + "".join(action + snap for action in events), archive, level=level, control=True)
    assert len(raw) == len(events) * row.size
    for index, (state, rng, a, b) in enumerate(row.iter_unpack(raw)):
        head, focus, flags, owner, rider, action, hp, saved, mode, bits, depth = struct.unpack_from(
            "<HHBBHBB2xBHIH", state)
        selected = (case != 8 or index >= 3) and index < (3 if case == 9 else 11)
        open_row = case in (4, 5, 6, 8, 10, 11) and 3 <= index < 11
        assert head == (671 if selected else 0)
        assert focus == (0x801 if case == 10 and 7 <= index < 11 else head)
        assert bool(flags & 1) == selected and bool(flags & 4) == open_row
        assert rider == owner == int(case >= 4) and hp == 1 and action == saved == 0
        assert (mode, depth) == ((2, 1) if open_row else (1, 0))
        shift, offset = struct.unpack_from("<BH", state, len(state) - 3)
        assert shift == (case == 10 and 6 <= index < 10)
        if case >= 10:
            assert offset == (index == 6 or (case == 10 and index > 6))
        if open_row:
            assert bits == 0x23
        if case == 7 and index in (3, 7):
            timers = struct.unpack_from("<4H", state, 21)
            assert timers == ((160, 0, 0, 0) if index == 3 else (158, 160, 0, 0))
        print(f"    {{{case}, {index}, 0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{a:08x}, 0x{b:08x}}},")
