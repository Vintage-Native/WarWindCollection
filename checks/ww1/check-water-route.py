"""WW.EXE level 1 shore detours, vehicle appends and unit waypoint retries."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
base = runpy.run_path(str(here / 'check-damage-sources.py'))
overlay, archive, loaded, poke, emit, tick, call = (
    base[k] for k in ('overlay', 'archive', 'loaded', 'poke', 'emit', 'tick', 'call'))
t, u = base['thing'](1), base['unit'](1)
opening = base['opening'] + call(0x412ea8, 0x80010002, 0, 0, 0)


def snapshot(t, u, vehicle):
    ranges = [(t, 38), (t + 71, 4), (u, 4), (u + 12, 28 if vehicle else 108), (0x57f1ac, 3),
              (0x57a990, 0x4800), (0x4f1f28, 0x12000), (0x4b3ae4, 4), (0x5425b8, 0x1a5e)]
    sample = ''.join(emit(a, n) for a, n in ranges)
    # Copy the request without its link, then walk the waypoint list without guest pointers.
    sample += f'''
mov $0x388e00,%edi
xor %eax,%eax
mov $96,%ecx
rep stosl
mov $0x388e00,%edi
mov 0x5e1dc0,%esi
test %esi,%esi
jz 1f
mov $26,%ecx
rep movsb
1: mov {u + 4},%esi
mov $0x388e20,%edi
2: test %esi,%esi
jz 3f
cmpl $0x388f70,%edi
jae 3f
mov (%esi),%eax
stosl
mov 8(%esi),%esi
jmp 2b
3: mov {u + 8},%esi
test %esi,%esi
jz 4f
mov (%esi),%eax
mov %eax,0x388f70
4:
    ''' + emit(0x388e00, 384)
    size = sum(n for _, n in ranges) + 384
    return sample, size


cases = [(106, 66, 106, 76), (106, 76, 106, 66), (108, 67, 108, 76), (105, 66, 105, 77),
         (106, 66, 106, 77), (106, 76, 106, 65), (106, 66, 106, 78), (106, 66, 106, 79)]


# Mode 1 starts parked, mode 2 already has its first waypoint, mode 3
# lets 0x42de44 retry the saved unit destination on reaching (25,57).
# Mode 4 clears only the footprint bit at an otherwise open goal.
appends = [(1, 106, 66, 104, 64), (1, 106, 66, 103, 66), (1, 106, 66, 106, 69),
           (1, 106, 66, 108, 68), (1, 106, 66, 106, 76), (1, 106, 66, 106, 66),
           (2, 107, 67, 107, 67), (2, 107, 67, 110, 68), (2, 107, 67, 106, 76),
           (3, 25, 57, 28, 57), (3, 25, 57, 26, 56), (3, 25, 57, 27, 58),
           (4, 106, 66, 108, 68), (4, 106, 66, 108, 69), (4, 106, 66, 109, 68)]


def capture(mode, coords):
    x, y, gx, gy = coords
    start, goal = x | y << 16, gx | gy << 16
    vehicle = mode in (1, 2, 4)
    sample, size = snapshot(base['thing'](671) if vehicle else t, 0x4e9828 if vehicle else u, vehicle)
    body = opening
    if mode != 3:
        body += poke(0x5440e5, 96, 1) + poke(0x5440e4, 61, 1) + poke(0x4b266d, 1, 1)
    if vehicle:
        body += ("push $12778; mov $1,%eax; mov $1,%edx; mov $101,%ebx;"
                 "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
        if mode == 2:
            body += call(0x4403d0, start, 0, 0, 0)
            body += 'mov %eax,%edx; mov $671,%eax; mov $0x43c838,%esi; call *%esi\n'
            body += call(0x43fb08, 671, 0, 0, 0)
        if mode == 4:
            body += f'andb ${255 ^ (128 >> (gx % 8))},{0x57df90 + gy*24 + gx//8}\n'
        body += call(0x443b78, 671, start, goal, 0x43c838)
        body += 'mov %eax,0x388dc0\n'
        sample += emit(0x388dc0, 4)
        size += 4
    elif mode == 3:
        body += call(0x42b344, 1, 0, 0, 0) + poke(u + 2, 0, 2) + poke(t + 25, y*192 + x, 2)
        body += f'andb $239,{t + 16}\n' + poke(u + 84, start, 4)
        body += call(0x443b78, 1, 24 | 57 << 16, start, 0x42da38)
        body += call(0x43a850, 1, 0, 0, 0) + poke(u + 84, goal, 4)
    else:
        body += call(0x4253ec, 1, 24, 57, 0)
        body += poke(t, 4, 1) + poke(t + 4, start, 4) + call(0x425210, 1, x, y, 0)
        body += call(0x42b344, 1, 0, 0, 0) + poke(u + 2, 0, 2) + poke(t + 25, gy*192 + gx, 2)
        body += f'andb $239,{t + 16}\n' + poke(u + 84, goal, 4)
        body += call(0x443b78, 1, start, goal, 0x42da38)
        body += 'test %eax,%eax; jz 5f; mov $1,%eax; mov $0x43a850,%esi; call *%esi; 5:\n'
        if coords in cases[4:6]:
            # Block the destination after the original queues the request.
            body += f'andb ${255 ^ (128 >> (gx % 8))},{0x57df90 + gy*24 + gx//8}\n'
        if coords == cases[6]:
            # Mode 2 appends to a point installed after the request.
            point = 107 | 67 << 16
            body += poke(u + 84, point, 4) + call(0x4403d0, point, 0, 0, 0)
            body += 'mov %eax,%edx; mov $1,%eax; mov $0x42da38,%esi; call *%esi\n'
        if coords == cases[7]:
            # The consumer reads the car tail even when the mover is a unit.
            body += poke(0x4e9828 + 8, u + 84, 4)
    body += sample
    if vehicle:
        body += 'cmpl $0,0x388dc0; jz 6f; mov $671,%eax; mov $0x43fb08,%esi; call *%esi; 6:\n'
    previous = 0
    for stage in (1, 8, 32, 80):
        body += tick * (stage - previous) + sample + emit(loaded['PRESENTED_PIXELS'], 307200)
        previous = stage
    data = overlay['present'](body, archive)
    records = struct.unpack(f'<{size}s' + f'{size}s307200s' * 4, data)
    row = (mode, *coords, *map(zlib.crc32, records))
    return '    {' + ', '.join(hex(n) for n in row) + '},\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--generate', action='store_true')
    args = parser.parse_args()
    rows = ''.join(capture(0, coords) for coords in cases)
    rows += ''.join(capture(row[0], row[1:]) for row in appends)
    path = here.parents[1] / 'source/ww1/core/water_route_refs.inc'
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('water routes differ from WW.EXE')
    print('PASS WW.EXE water routes')
