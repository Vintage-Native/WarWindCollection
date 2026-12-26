"""WW.EXE level 1 effect-source hits and subtype-specific death callbacks."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
o = runpy.run_path(str(here / 'check-orders.py'))
overlay, loaded, archive, menu, poke, emit = (o[k] for k in ('overlay', 'loaded', 'archive', 'menu', 'poke', 'emit'))
tick = loaded['timer_tick']()
opening = overlay['campaign']['opening_layers'](0, archive.read_bytes(), menu)
opening += menu['bind_archive_module'](2, 0) + poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1)
opening += menu['pointer'](0x200, (260, 252)) + tick * 2
call = loaded['call']


def thing(n):
    return 0x5044a0 + 124*n


def unit(n):
    return 0x4ea7a0 + 120*n


ranges = [(0x4b264c, 1), (0x4b3ae4, 4), (0x5425b8, 0x1a5e), (0x57a990, 0x4800),
          (0x4f1f28, 0x12000), (0x5440f8, 514), (0x4b6594, 140)]
for n, slot in ((1, 1), (2, 23), (3, 24), (4, 25), (5, 26), (6, 28), (681, 80)):
    ranges += [(thing(n), 29), (thing(n) + 37, 1), (unit(slot), 4), (unit(slot) + 12, 108)]
for n in (671, 672, 673):
    ranges += [(thing(n), 29), (thing(n) + 77, 4)]
sample = ''.join(emit(a, n) for a, n in ranges)
sample += 'mov $0x49a7c2,%esi; call *%esi; mov %eax,%esi; mov $4,%ecx; movw $0xe9,%dx; rep outsb\n'
size = sum(n for _, n in ranges) + 4


def capture(mode):
    body = opening + call(0x412ea8, 0x80010002, 0, 0, 0)
    if mode < 4:
        # Recurring effect 672 points to a slot now occupied by effect 671.
        body += call(0x426b34, 3, 7, 1, 0) + call(0x426b34, 1, 7, 671, 0)
        for n in (671, 672):
            body += poke(thing(n) + 4, 27 | 58 << 16, 4)
        body += poke(thing(672) + 20, 2, 4)
        if mode & 1:
            body += 'orb $8,0x544194\n'
        if mode & 2:
            body += poke(unit(25) + 16, 1, 2)
    elif mode < 13:
        subtype = (0, 5, 2, 1, 63, 63, 63, 0, 5)[mode - 4]
        body += poke(thing(4), subtype, 1) + poke(thing(4) + 8, 2, 1)
        if mode == 7:
            body += poke(unit(25) + 2, 1, 2)
            for n, slot, target in ((2, 23, 1), (3, 24, 6)):
                body += poke(thing(n), 0, 1) + poke(unit(slot) + 21, 1, 1)
                body += poke(unit(slot) + 2, target, 2) + f'orb $16,{unit(slot) + 36}\n'
        if mode in (9, 10):
            # Move the explosion center next to units 3 and 6.
            body += poke(thing(4) + 4, 26 | 60 << 16, 4)
            if mode == 10:
                body += poke(unit(28) + 16, 1, 2)
        if mode in (11, 12):
            body += f'orb $32,{thing(4) + 16}\n'
        body += call(0x45aa4c, 1, 4, 0xfc18, 0)
    elif mode < 23:
        seed = 15 if mode == 14 else (2 if mode == 20 else 0)
        body += f'mov $0x49a7c2,%esi; call *%esi; movl ${seed},(%eax)\n'
        if mode < 17 or mode >= 21:
            body += poke(thing(4), 1, 1)
            if mode == 15:
                for n in (4, 3, 4, 2052):
                    body += call(0x426ef8, n, 35, 7, 0)
        else:
            body += poke(thing(1), 4, 1)
            body += poke(unit(1) + 16, (119, 1, 10, 81)[mode - 17], 2)
            if mode == 19:
                body += f'orb $1,{thing(1) + 16}\n'
        if 16 <= mode <= 20:
            body += poke(unit(25) + 16, 1, 2)
        body += call(0x45c3cc, 1, 4, int(mode == 14), 0)
    elif mode < 25:
        body += f'orl $0x100000,{unit(25) + 35}\n'
        if mode == 24:
            body += f'orl $0x40000,{unit(25) + 35}\n'
        body += call(0x426ef8, 4, 1, 8, 0) + call(0x426ef8, 4, 1, 9, 0)
    else:
        # A saved target ID whose slot now holds another kind.
        kind = (0, 4, 6, 7, 9, 8, 8, 8, 8, 4, 4, 5, 8, 2, 2, 2, 3, 3, 8, 8, 4, 6)[mode - 25]
        x = 35 if mode in (32, 34, 38, 39, 41) else 25
        body += poke(thing(671) + 1, kind, 1) + poke(thing(671) + 2, 25, 2)
        body += poke(thing(671) + 4, x | 57 << 16, 4)
        body += poke(unit(1) + 2, 671, 2) + poke(unit(1) + 21, 1, 1)
        body += f'orb $16,{unit(1) + 36}\n'
        if mode >= 43:
            body += f'orb $2,{thing(1) + 16}\n'
            if mode == 44:
                body += f'orb $2,{thing(1) + 20}\n'
        if mode in (41, 42):
            body += poke(0x4e9800 + 40*25 + 21, 1, 1)
        if 38 <= mode <= 42:
            body += poke(thing(1), 4, 1)
            if mode == 39:
                body += poke(0x4b2640, 1, 2) + poke(0x4b274c, 1, 2)
                body += f'orb $5,{thing(1) + 16}\n'
        if mode in (35, 36):
            # Only the bottom right corner of a two-by-two target overlaps.
            body += (f'movzbl {0x4b3c45 + 32*12},%eax; mov $23,%edx; sub %eax,%edx; '
                     f'mov %dx,{thing(671) + 4}; add $33,%edx; mov %dx,{thing(671) + 6}\n')
        if mode in (31, 33, 37):
            body += call(0x425210, 671, x, 57, 0)
        if mode in (33, 37):
            body += poke(thing(1) + 37, 3, 1) + f'orb $2,{thing(1) + 20}\n'
            body += f'mov $0x49a7c2,%esi; call *%esi; movl ${int(mode == 37)},(%eax)\n'
    elapsed = {21: 79, 22: 80, 23: 2, 24: 2}.get(mode, 1)
    snapshot, length = sample, size
    if mode >= 25:
        snapshot += emit(thing(1) + 29, 8) + emit(0x4b2640, 2) + emit(0x4b274c, 2)
        length += 12
    body += snapshot + tick * elapsed + snapshot + emit(loaded['PRESENTED_PIXELS'], 307200)
    data = overlay['present'](body, archive)
    records = struct.unpack(f'<{length}s{length}s307200s', data)
    return '    {' + ', '.join(hex(n) for n in (mode, *map(zlib.crc32, records))) + '},\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--generate', action='store_true')
    args = parser.parse_args()
    rows = ''.join(capture(mode) for mode in range(47))
    path = here.parents[1] / 'source/ww1/core/damage_source_refs.inc'
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('damage source checks differ from WW.EXE')
    print('PASS WW.EXE damage sources')
