#!/usr/bin/env python3
"""Generate build_release_refs.inc for level 1 construction and bridge extensions."""
from pathlib import Path
import runpy
import struct
import zlib

o = runpy.run_path(str(Path(__file__).with_name("check-command-overlay.py")))
poke, loaded, emit = (o[k] for k in ("poke", "loaded", "emit"))
key, tick = loaded["click_message"], loaded["timer_tick"]()
t, u = 0x50451c, 0x4ea818
# Site, completion or cancellation tick, final object slot, extension
# displacement in bytes and optional (tick, replacement corner pair).
cases = [
    ('B', 24, 55, 730,   3,    0, None),
    ('D', 25, 57, 242, 219,    0, None),
    ('N', 25, 57, 722,   3,    0, None),
    ('B', 24, 55,  22, 672, -768, None),
    ('B', 23, 58,  22, 672,  768, None),
    ('B', 25, 56,  22, 672,    4, None),
    ('B', 22, 56,  22, 672,   -4, None),
    ('B', 24, 55,   8, 671,    0, (7, 0xf800f800)),
    ('B', 24, 55,  10, 671,    0, (9, 0xf800f800)),
    # Point the only remaining water cell at stationary unit 2.
    ('B', 24, 55,   8, 671,    0, (7, 0xf800f002)),
]
# Mouse point, final D cell and removal timer, final N cell. The
# minimap advances two world cells per pixel. N disappears at 118.
corners = [
    ((530, 136), (0, 0), 379, (4, 9)),
    ((625, 136), (190, 0), 595, (73, 40)),
    ((530, 231), (0, 190), 579, (16, 105)),
    ((625, 231), (190, 190), 863, (73, 96)),
]
# Empty route, occupied waypoint, open ground, then each minimap corner.
for _ in range(3 + len(corners)):
    cases.extend((letter, 25, 57, 6, 671, 0, None) for letter in 'DN')
shift_start = len(cases)
cases.extend((letter, 25, 57, 6, 671, 0, None) for letter in 'DN')
occupied_start = len(cases)
cases.extend((letter, 25, 57, 6, 671, 0, None) for letter in 'DNNNNN')
for variant, (letter, x, y, done, made, offset, change) in enumerate(cases):
    active = variant >= 10
    clicks = variant >= 14
    shift = shift_start <= variant < occupied_start
    occupied = variant >= occupied_start
    space = variant >= occupied_start + 3
    overlap = variant == occupied_start + 4
    excluded = variant == occupied_start + 5
    foreign = variant == occupied_start + 2 or excluded
    corner = 16 <= variant < shift_start
    if corner:
        point_on_map, d_cell, d_removed, n_cell = corners[(variant-16)//2]
        final_cell, removed = (d_cell, d_removed) if letter == 'D' else (n_cell, 118)
    destination = {12: (58 << 16) | 22, 13: (60 << 16) | 25}.get(variant)
    body, archive, level, front = o["camera_setup"](1, (300, 240), side=0)
    body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
    body += poke(t, 14, 1) + poke(0x544124, 10000, 4) + poke(0x544188, 0xffffffff, 4) + poke(0x544137, 0x10101, 4)
    body += key(0x100, ord('B'), 1) + tick
    cell = 0x4f1f28 + 384*y + 2*x
    if offset or change or active:
        body += poke(0x4b2660, 1, 1)
    if letter == 'B':
        for delta in {768: (384, 386), 4: (2, 386), -4: (0, 384)}.get(offset, (0, 2)):
            body += poke(cell+delta, 0xf000, 2)
    if offset:
        for delta in (0,384):
            body += poke(cell+offset+delta, 0xf000f000, 4)
    point = ((x-13)*24+12, (y-47)*24+12)
    pos = point[0] | point[1] << 16
    body += o["menu"]["pointer"](0x200, point) + key(0x100, ord(letter), 1) + tick*2
    body += emit(0x544072, 2) + key(0x201, 1, pos) + key(0x202, 0, pos)
    ranges = [(t, 124), (u, 4), (u+12, 108), (0x4b60ec, 8), (0x4b2748, 4), (0x544124, 12),
              (0x4b26d0, 2), (cell, 4), (cell+384, 4), (0x4b3ae4, 4), (0x5425b8, 6750),
              (0x57a990, 0x4800)]
    if offset:
        ranges += [(cell+offset, 4), (cell+offset+384, 4)]
    obj = 0x5044a0 + 124 * made
    if occupied:
        ranges += [(0x4b265a, 4)]
    if active:
        ranges += [(obj, 124), (0x4ea7a0 + 4*120, 120)]
        # Adjacent actors 2 and 3 use slots 23 and 24. Skip route pointers.
        for actor, slot in [(2, 23), (3, 24)]:
            address = 0x4ea7a0 + 120*slot
            ranges += [(0x5044a0 + 124*actor, 124), (address, 4), (address+12, 108)]
    if clicks:
        ranges += [(0x4b2640, 2), (0x4b274c, 2)]
        ranges += [(0x4f1f28 + row*384 + 50, 14) for row in range(55, 62)]
    sample = "".join(emit(a,n) for a,n in ranges)
    sample += "mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb;\n"
    crc, output = loaded["install_crc"]()
    sample += (f"mov $-1,%eax; mov ${loaded['PRESENTED_PIXELS']},%esi; mov $307200,%ecx;"
               f"mov ${crc},%ebx; call *%ebx;\n") + output
    count = done + 8 if variant < 4 else 36
    if clicks:
        count = 288 if letter == 'D' else 42
    if corner:
        count = removed + (5 if letter == 'D' else 6)
    if shift:
        count = 16
    # The release resumes the cursor on the live front surface before the next Flip.
    release = sample.replace(f"mov ${loaded['PRESENTED_PIXELS']},%esi", f"mov {front},%esi")
    body += release
    remaining = count
    if shift:
        # Add the object to the worker selection, release Shift and cancel
        # on open ground. The stub supplies the high bit of VK_SHIFT.
        body += (tick + sample) * 8 + poke(0x388604, 0x8000, 4)
        body += key(0x204, 2, pos) + key(0x205, 0, pos) + tick + sample
        body += poke(0x388604, 0, 4) + o["menu"]["pointer"](0x200, (444, 300)) + tick + sample
        pos = 444 | 300 << 16
        body += key(0x204, 2, pos) + key(0x205, 0, pos) + tick + sample
        remaining -= 11
    elif clicks:
        # Right-click, left-click the object, then target open ground or the minimap.
        body += (tick + sample) * 8
        body += key(0x204, 2, pos) + key(0x205, 0, pos) + tick + sample
        body += o["menu"]["pointer"](0x200, (300, 252)) + tick + sample
        body += key(0x201, 1, pos) + key(0x202, 0, pos) + tick + sample
        goal = point_on_map if corner else (276, 252) if occupied else (444, 300)
        pos = goal[0] | goal[1] << 16
        body += o["menu"]["pointer"](0x200, goal) + tick + sample
        if space:
            body += poke(0x388608, 0x8000, 4) + poke(obj+37, 90, 1)
        if overlap:
            tile = obj + 124
            body += poke(cell-2, 0xf800 | 672, 2) + poke(tile, 0x501, 2)
            body += poke(tile+14, 1, 2) + poke(tile+24, 2, 1)
        if excluded:
            body += poke(t, 0x118, 2)
        # Isolate the owner test at 0x428376 without changing the later simulation.
        if foreign:
            body += poke(t+24, 2, 1)
        body += key(0x201, 1, pos) + key(0x202, 0, pos)
        if foreign:
            body += poke(t+24, 1, 1)
        if excluded:
            body += poke(t, 0x20e, 2)
        if overlap:
            body += poke(cell-2, 0xf801, 2) + poke(tile, 0, 2)
            body += poke(tile+14, 0, 2) + poke(tile+24, 0, 1)
        if space:
            body += poke(0x388608, 0, 4)
        body += tick + sample
        remaining -= 13
    elif active:
        # After placement use 0x42b344 (AX id, DX state) and a short event 1.
        body += (tick + sample) * 8 + poke(0x4b26b8, 5, 2)
        body += f"mov ${made},%eax; mov $1,%edx; mov $0x42b344,%ebx; call *%ebx;\n"
        if destination:
            # Install one point via 0x42da38 (AX thing, EDX list).
            body += poke(0x4ea7a0 + 4*120 + 84, destination, 4)
            body += ("mov $12,%eax; mov $0x41056c,%esi; call *%esi; "
                     f"movl ${destination},(%eax); mov %eax,%edx; mov ${made},%eax; "
                     "mov $0x42da38,%esi; call *%esi;\n")
        remaining -= 8
    if change:
        when, cells = change
        body += (tick + sample) * (when-1) + poke(cell, cells, 4)
        remaining -= when-1
    body += f"mov ${remaining},%eax; 7:push %eax;\n" + tick + sample + "pop %eax;dec %eax;jnz 7b\n"
    body += emit(obj, 124)
    if offset:
        body += emit(obj-124, 124)
    if letter != 'B':
        body += f"movzwl {obj+2},%esi; imul $120,%esi; add $0x4ea7a0,%esi; mov $120,%ecx; mov $0xe9,%dx; rep outsb;\n"
    data = o["present"](body, archive, level=level, control=shift, space=space)
    assert struct.unpack_from('<H', data)[0] == 77
    size = sum(n for a,n in ranges)
    last = 2 + (count+1)*(size+8)
    record = data[last:]
    if shift:
        assert record[1] == 8
    elif active:
        assert record[1] == 0
    elif not change:
        assert record[1] == (4 if letter == 'B' else 8)
    if offset:
        assert record[125] == 4 and record[8] == (1 if variant <= 4 else 4)
        assert record[132] == (0, 2, 3, 5)[variant-3]
    for i,(state,rng,frame) in enumerate(struct.iter_unpack(f'<{size}sII',data[2:last])):
        # The original worker changes to state 1 during the southeast
        # D flight. Check the full record throughout the encounter.
        worker = {'B':73, 'D':79, 'N':80}[letter] if i < done else 0
        if corner and point_on_map == (625, 231) and letter == 'D' and i >= 766:
            worker = 1
        assert state[137] == worker, (variant, i)
        if clicks:
            state = bytearray(state)
            if shift:
                if i >= 9:
                    grouped = i < 11
                    assert struct.unpack_from('<HH', state, -102) == (1, 0x801 if grouped else 1)
                    assert struct.unpack_from('<H', state, 69)[0] == (671 if grouped else 0)
                    assert struct.unpack_from('<H', state, -751)[0] == int(grouped)
            elif i in (9, 11, 13):
                selected = 671 if i != 13 else 0
                assert struct.unpack_from('<HH', state, -102) == (selected, selected)
            if not shift and i == 13:
                assert state[-818+145] == 1
            if occupied:
                if i == 13:
                    marker = (672, 19) if overlap else (1, 19) if foreign and not excluded else (0, 0)
                    assert struct.unpack_from('<HH', state, -822) == marker, (variant, struct.unpack_from('<HH', state, -822))
                    if space:
                        assert state[-818+37] == (0 if excluded else 90), (variant, state[-818+37])
                if i == (267 if letter == 'D' else 24):
                    assert state[-817] == 0
                    assert struct.unpack_from('<H', state, 132)[0] == (95 if letter == 'D' else 49)
            if corner:
                if i == removed - 1:
                    assert state[-817] == 8
                    assert struct.unpack_from('<HH', state, -814) == final_cell
                if i == removed:
                    assert state[-817] == 0
            for pos in (-690, -686):
                ptr = struct.unpack_from('<I', state, pos)[0]
                struct.pack_into('<I', state, pos, bool(ptr))
        elif active:
            if i == 8:
                assert state[-716:-712] == bytes([letter == 'D', 8, 4, 0])
            if destination:
                # Normalize the head and tail pointers to presence bytes.
                state = bytearray(state)
                for pos in (-588, -584):
                    ptr = struct.unpack_from('<I', state, pos)[0]
                    assert bool(ptr) == (9 <= i < 20)
                    struct.pack_into('<I', state, pos, bool(ptr))
                if i == 18:
                    assert struct.unpack_from('<I', state, -712)[0] == destination
                if i == (32 if letter == 'D' else 25):
                    assert state[-715] == 0
            elif i == count:
                assert struct.unpack_from('<H', state, 132)[0] == (99 if letter == 'D' else 91)
        if i == count and 4 <= variant < 10:
            assert struct.unpack_from('<I', state, 248)[0] == (9200 if offset else 9600 if variant == 8 else 10000)
        print(f"    {{0x{zlib.crc32(state):08x}, 0x{rng:08x}, 0x{frame:08x}, 0x{zlib.crc32(record) if i==count else 0:08x}}},")
