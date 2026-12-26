"""Level 1 waypoint resumption when 0x459f48 detaches pursuers."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
base = runpy.run_path(str(here / 'check-nearby-score.py'))
overlay, loaded, archive, poke, emit, tick = (
    base[k] for k in ('overlay', 'loaded', 'archive', 'poke', 'emit', 'tick'))


def capture(vehicle, mode):
    # The opening fixture enters below the blend-table setup at 0x41f3fa.
    body = base['opening'] + loaded['call'](0x412ea8, 0x80010002, 0, 0, 0)
    if vehicle:
        body += ("push $10588; mov $1,%eax; mov $1,%edx; mov $101,%ebx;"
                 "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
    actor = 671 if vehicle else 4
    t = 0x5044a0 + 124*actor
    u = 0x4ea7a0 + 120*(1 if vehicle else 25)
    c = 0x4e9828
    body += poke(0x4b2640, 1, 2) + poke(t + 69, 6, 2)
    body += poke((c if vehicle else u) + 2, 2, 2) + poke(c + 20 if vehicle else u + 21, 1, 1)
    body += f'orb $6,{t + 18}; orb $6,{u + 37}\n'
    # Current point, loop sentinel, end sentinel, or two successive points.
    points = [(30, 55, 255), (30, 55, 254), (255,), (30, 55, 32, 54, 255), (255,), (30, 55, 255)][mode]
    body += poke(t + 85, 2 if mode == 1 else 0, 1)
    for i, b in enumerate(points):
        body += poke(t + 86 + i, b, 1)
    if mode == 5:
        body += poke(0x4b66ec, 1, 4) + f'orb $16,{t + 18}\n'
    body += loaded['call'](0x459f48, 2, 0, 0, 0)
    if mode == 5:
        body += poke(0x4b66ec, 0, 4)
    ranges = [(0x4b2640, 2), (0x4b265a, 4), (0x4b33b8, 4), (0x5424b8, 4),
              (t, 29), (t + 37, 1), (t + 69, 6), (t + 85, 6),
              (u, 4), (u + 12, 108), (0x5425b8, 0x1a5e), (0x57a990, 0x4800)]
    if vehicle:
        ranges += [(c, 4), (c + 12, 28)]
    if mode == 4:
        # The retained U+37 bit 1 recruits nearby idle subtype-zero units.
        recipient, slot = 0x5044a0 + 124 * 6, 0x4ea7a0 + 120 * 28
        body += poke(recipient, 0, 1) + poke(slot + 21, 0, 1) + poke(slot + 2, 4, 2)
        body += poke(u + 2, 2, 2) + loaded['call'](0x426ef8, 6, 160, 31, 0)
        ranges += [(recipient, 29), (slot, 4), (slot + 12, 108)]
    sample = ''.join(emit(a, n) for a, n in ranges)
    size = sum(n for _, n in ranges)
    stages = range(1, 7) if mode == 4 else (1, 12, 24, 48, 96, 160)
    body += sample
    previous = 0
    for stage in stages:
        body += tick * (stage - previous) + sample + emit(loaded['PRESENTED_PIXELS'], 307200)
        previous = stage
    data = overlay['present'](body, archive)
    records = struct.unpack(f'<{size}s' + f'{size}s307200s' * len(stages), data)
    return '    {' + ', '.join(hex(n) for n in (vehicle, mode, *map(zlib.crc32, records))) + '},\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--generate', action='store_true')
    args = parser.parse_args()
    rows = ''.join(capture(vehicle, mode) for vehicle in (0, 1) for mode in range(4))
    rows += capture(0, 4) + capture(0, 5) + capture(1, 5)
    path = here.parents[1] / 'source/ww1/core/pursuit_queue_refs.inc'
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('pursuit queue differs from WW.EXE')
    print('PASS WW.EXE pursuit queue')
