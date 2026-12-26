#!/usr/bin/env python3
"""Generate research_key_refs.inc for a local level 1 H order through completion."""
from pathlib import Path
import argparse
import runpy
import struct
import zlib

parser = argparse.ArgumentParser(description=__doc__)
choices = parser.add_mutually_exclusive_group()
choices.add_argument("--vehicle", action="store_true", help="generate vehicle_research_refs.inc for B, G, right click, H, B, G")
choices.add_argument("--interrupted", action="store_true", help="generate interrupted_research_refs.inc for loss of house 49")
choices.add_argument("--pursuit", choices=("equal", "far", "disconnected"),
                     help="generate pursuit_refs.inc rows in the listed order for timers 637 through 651")
args = parser.parse_args()
pursuit = args.pursuit
vehicle, interrupted = args.vehicle, args.interrupted

overlay = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
probe, poke, loaded, menu, emit = (overlay[k] for k in ("probe", "poke", "loaded", "menu", "emit"))
archive = probe.app / "Data" / "RES.000"
body = overlay["campaign"]["opening_layers"](0, archive.read_bytes(), menu)
body += menu["bind_archive_module"](2, 0)
player, house = 0x5440f8, 0x5044a0 + 124 * 49
body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2) + menu["pointer"](0x200, (300, 240))
# Move the house footprint to the selected leader and supply the research costs.
body += "mov $49,%eax; mov $0x44a778,%esi; call *%esi;\n"
body += poke(house, 4, 1) + poke(house + 24, 1, 1) + poke(house + 4, 24 | (57 << 16), 4)
if vehicle or interrupted:
    body += poke(0x50451c, 14, 1)
body += poke(player + 44, 10000 if vehicle or interrupted else 1000, 4)
body += poke(player + 52, 7500 if interrupted else 2500, 4)
body += "mov $49,%eax; mov $24,%edx; mov $57,%ebx; mov $0x44b99c,%esi; call *%esi;\n"
crc, output = loaded["install_crc"]()
ranges = [(0x4b60ec, 18), (0x4b6168, 6), (player + 44, 12), (player + 144, 4),
          (0x50451c, 124), (0x4ea818, 120), (0x4b3ae4, 4), (0x4b271c, 6),
          (0x4da378, 360), (0x4da4e8, 8), (0x5425b8, 0x1a5e)]
# The new footprint blocks sight on timer 635. Include all three participants,
# omitting the two process-specific route pointers in their unit records.
for actor, slot in ((2, 23), (4, 25), (8, 35)):
    unit = 0x4ea7a0 + 120 * slot
    ranges.extend([(0x5044a0 + 124 * actor, 124), (unit, 4), (unit + 12, 108)])
if vehicle or interrupted:
    ranges.append((0x4b6104, 4))  # construction submenu mask
if interrupted:
    ranges.extend([(house, 81), (0x503f2f, 7)])
if pursuit:
    ranges.append((0x57a990, 0x4800))
sample = "".join(emit(a, n) for a, n in ranges)
sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
frame_crc = (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
           f"mov ${crc},%ebx; call *%ebx;\n") + output
# opening_layers supplies a separate front page. Until the first Flip the
# capture buffer is uninitialized, so inspect the locked page on both sides of the first key.
front = (emit(loaded["FLIP_COUNT"], 4) +
         "mov 0x4c2c04,%esi; mov 4(%esi),%esi; mov $307200,%ecx; mov $0xe9,%dx; rep outsb;\n")
body += front + loaded["click_message"](0x100, ord("B" if vehicle else "H"), 1) + front + sample
sample += frame_crc
last = 651 if pursuit else 2163 if interrupted else 763 if vehicle else 740
body += f"mov ${last},%eax; 7:push %eax;\n"
keys = []
if vehicle:
    keys = [(2, "G"), (3, None), (41, "H"), (762, "B"), (763, "G")]
if interrupted:
    keys = [(722, "H"), (1442, "H"), (2162, "B"), (2163, "G")]
for step, key in keys:
    body += f"cmpl ${last - step + 1},(%esp); jne 8f;\n"
    if key:
        body += loaded["click_message"](0x100, ord(key), 1)
    else:
        for msg, buttons in [(0x204, 2), (0x205, 0)]:
            body += loaded["click_message"](msg, buttons, 300 | (240 << 16))
    body += "8:\n"
if not (vehicle or interrupted):
    # Distinguish the 0x45d13a pursuit restart from state/target writes.
    # The countdown includes the timer about to execute.
    body += f"cmpl ${last - 637 + 1},(%esp); jne 9f; orb $64,{0x5044a0 + 2 * 124 + 16}; 9:\n"
if pursuit:
    body += f"cmpl ${last - 637 + 1},(%esp); jne 9f;\n"
    if pursuit == "disconnected":
        cell = 61 * 192 + 25
        body += poke(0x605dd0 + cell, 0, 1) + poke(0x5e1dd0 + 4 * cell, 1, 4)
    else:
        # Subtype 18 has range 5. The live target is at (25,61).
        x = 30 if pursuit == "equal" else 31
        body += poke(0x4ea7a0 + 120 * 23 + 84, x | (61 << 16), 4)
    body += "9:\n"
body += loaded["timer_tick"]() + sample + "pop %eax; dec %eax; jnz 7b\n"
data = overlay["present"](body, archive, timeout=600)
flips, before, flips_after, after = struct.unpack_from("<I307200sI307200s", data)
assert flips == flips_after == 0 and before == after
# Step zero records the change in the live page, since the startup logger
# skips the briefing artwork retained by the normal menu path.
data = data[8 + 2 * 307200:]
size = sum(n for _, n in ranges) + 8
delta = zlib.crc32(before) ^ zlib.crc32(after)
data = data[:size - 4] + struct.pack("<I", delta) + data[size - 4:]
assert len(data) == size * (last + 1)
for step in range(last + 1):
    row = data[size * step:size * (step + 1)]
    if interrupted:
        known = 0 if step < 721 else 0x800 if step < 1441 else 0x8800
        if step in (633, 634, 1676, 2025):
            assert struct.unpack_from("<H", row, size - 13)[0] == {633:400, 634:388, 1676:264, 2025:0}[step]
        assert row[size - 96 + 24] == int(step < 2025), step
        assert row[185] == (0 if step in (721, 1441) or step >= 2126 else 1 if step >= 2048 else 19), step
        if step == 2163:
            assert struct.unpack_from("<HH", row) == (0, 2)
    elif vehicle:
        known = 0 if step < 761 else 0x10
        assert row[185] == (19 if 41 <= step < 761 else 0), step
        if step in (1, 2, 762):
            assert struct.unpack_from("<HH", row) == (0, 2), step
            assert bool(struct.unpack_from("<I", row, size - 12)[0] & (1 << 12)) == (step == 762)
        if step == 763:
            assert struct.unpack_from("<HH", row) == (71, 8)
    else:
        known = 0 if step <= 720 else 0x800
        assert row[185] == (19 if step <= 720 else 0)
    assert struct.unpack_from("<I", row, 36)[0] == known, step
    if pursuit:
        if step < 637:
            continue
        if step == 637:
            # Three (thing, unit without pointers) pairs precede the pass maps.
            first = size - 8 - 0x4800 - 3 * (124 + 112)
            assert struct.unpack_from("<HH", row, first + 472 + 4) == (25, 61)
            unit = first + 124
            assert struct.unpack_from("<HH", row, unit + 84 - 8) == (30 if pursuit == "equal" else 25, 61)
            assert row[unit + 21 - 8] == (0 if pursuit == "disconnected" else 1)
            assert struct.unpack_from("<H", row, unit + 2)[0] == (0 if pursuit == "disconnected" else 8)
    rng, frame = struct.unpack_from("<II", row, size - 8)
    print(f"    {{0x{zlib.crc32(row[:-8]):08x}, 0x{rng:08x}, 0x{frame:08x}}},")
