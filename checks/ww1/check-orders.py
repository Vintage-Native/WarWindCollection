#!/usr/bin/env python3
"""Replay level 1 ordinary ground, group, formation and object orders in WW.EXE."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
core = here.parents[1] / 'source/ww1/core'
overlay = runpy.run_path(str(here / 'check-command-overlay.py'))
menu, loaded, probe, poke, emit = (overlay[k] for k in ('menu', 'loaded', 'probe', 'poke', 'emit'))
archive = probe.app / 'Data' / 'RES.000'


def click(x, y):
    point = x | y << 16
    mouse = loaded['click_message']
    return mouse(0x200, 0, point) + mouse(0x201, 1, point) + mouse(0x202, 0, point)


def object_orders():
    tick = loaded['timer_tick']()
    body = overlay['campaign']['opening_layers'](0, archive.read_bytes(), menu)
    body += menu['bind_archive_module'](2, 0) + poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1)
    body += menu['pointer'](0x200, (260, 252)) + tick * 2 + click(276, 264) + tick
    item = 0x5044a0 + 124 * 662
    ranges = [(0x4b2659, 5), (0x4b33b8, 4), (0x5424b8, 4), (0x50451c, 29),
              (0x4ea818, 4), (0x4ea818 + 12, 108), (item, 27), (0x5425b8, 0x1a5e)]
    state = ''.join(emit(a, n) for a, n in ranges)
    fmt = f"<{sum(n for _, n in ranges)}s18432s307200s"
    step = state + emit(0x57a990, 0x4800) + tick + emit(loaded['PRESENTED_PIXELS'], 307200)
    rows = []
    for sub in (3, 1, 2):
        # Preserve the level 1 chain. Only vary the dispatch byte at (26,59).
        setup = body + (poke(item, sub, 1) if sub != 3 else '') + click(324, 288)
        data = overlay['present'](setup + step * 22, archive)
        for stage, record in zip(range(22), struct.iter_unpack(fmt, data), strict=True):
            if not stage:
                assert struct.unpack_from('<HH', record[0], 1) == ((0, 0) if sub == 3 else (662, 20))
            rows.append('    {' + ', '.join(f'{zlib.crc32(part):#010x}' for part in record) + '},\n')
    return ''.join(rows)


def vehicle_orders():
    """Board vehicle 671, then issue ordinary orders from the map."""
    tick = loaded['timer_tick']()
    base = overlay['campaign']['opening_layers'](0, archive.read_bytes(), menu)
    base += menu['bind_archive_module'](2, 0) + poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1)
    base += menu['pointer'](0x200, (260, 252))
    car, item, other = (0x5044a0 + 124 * n for n in (671, 662, 682))
    # Exclude raw route pointers from the car and unit records.
    ranges = [(0x4b2640, 2), (0x4b274c, 2), (0x4b2659, 5), (0x4b33b8, 4), (0x5424b8, 4),
              (car, 39), (0x4e9828, 4), (0x4e9834, 28), (item, 27), (other, 29),
              (0x4ea7a0 + 120 * 90, 4), (0x4ea7a0 + 120 * 90 + 12, 108), (0x5425b8, 0x1a5e),
              (0x5044a0 + 124 * 672, 39), (0x503f28 + 7 * 5, 7), (0x4e9850, 4), (0x4e985c, 28)]
    fmt = f"<{sum(n for _, n in ranges)}s18432s73728s307200s"
    sample = ''.join(emit(a, n) for a, n in ranges)
    sample += emit(0x57a990, 0x4800) + emit(0x4f1f28, 0x12000) + emit(loaded['PRESENTED_PIXELS'], 307200)
    rows = []
    for case in range(13):
        sub = case % 4 if case <= 10 else 0
        body = base + (poke(0x544124, 100, 4) if sub == 3 else '') + tick * 2
        body += (f"push $10588; mov $1,%eax; mov ${sub},%edx; mov $101,%ebx;"
                 "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
        body += click(276, 264) + tick * 2 + click(396, 192) + tick * 24 + click(396, 192) + tick
        if case < 4:
            body += poke(item, 1, 1) + click(324, 288)
        elif case < 8:
            body += poke(other + 24, 2, 1) + click(396, 372)
        elif case == 8:
            body += click(324, 288)
        else:
            # Place a second target through the original creation routines.
            if case in (9, 11):
                body += ("push $2; mov $1,%eax; mov $30,%edx; mov $55,%ebx;"
                         "xor %ecx,%ecx; mov $0x44ba34,%esi; call *%esi;\n")
                body += poke(0x503f28 + 7 * 5 + 2, 300, 2)
            else:
                body += ("push $10590; mov $1,%eax; mov $2,%edx; mov $101,%ebx;"
                         "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
                body += poke(0x5044a0 + 124 * 672 + 24, 2, 1) + poke(0x4e9800 + 80 + 21, 80, 1)
            body += tick * 2 + click(444, 204)
        body += sample + "mov $21,%eax; 7:push %eax;\n" + tick + sample + "pop %eax; dec %eax; jnz 7b\n"
        data = overlay['present'](body, archive)
        for step, record in zip(range(22), struct.iter_unpack(fmt, data), strict=True):
            if not step:
                marker = 662 if case < 4 else 682 if case < 8 else 0 if case == 8 else 672
                assert struct.unpack_from('<HH', record[0]) == (671, 671)
                assert struct.unpack_from('<H', record[0], 5)[0] == marker
            rows.append('    {' + ', '.join(f'{zlib.crc32(part):#010x}' for part in record) + '},\n')
    return ''.join(rows)


def formation_cases():
    rows = []
    for case in [(6, 28, 55), (8, 28, 55), (0, 28, 55), (6, 0, 191),
                 (8, 191, 0), (6, 0, 60), (8, 191, 60), (6, 191, 191)]:
        refs = overlay['group_orders'](control=True, formation_case=case)
        rows.append("    {{" + ", ".join(map(str, case)) + "}, {\n" + refs + "    }},\n")
    return ''.join(rows)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--generate', action='store_true', help='refresh formation, object and vehicle order references')
    args = parser.parse_args()
    vehicles = vehicle_orders()
    path = core / 'vehicle_map_order_refs.inc'
    if args.generate:
        path.write_text(vehicles)
    elif path.read_text() != vehicles:
        raise SystemExit('vehicle map orders differ from WW.EXE')
    print('PASS WW.EXE 286 vehicle map order snapshots')
    rows = object_orders()
    path = core / 'object_order_refs.inc'
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('object orders differ from WW.EXE')
    print('PASS WW.EXE 66 object order snapshots')
    for cancel in (False, True):
        overlay['ground_clicks'](cancel)
    overlay['group_retry_calls']()
    refs = (core / 'command_overlay_refs.inc').read_text()
    for name, control in (('group', False), ('formation', True)):
        expected = refs.split(f'constexpr unsigned {name}_refs[][4] = {{\n')[1].split('};')[0]
        if overlay['group_orders'](control=control) != expected:
            raise SystemExit(f'{name} orders differ from WW.EXE')
    keys = ''.join(overlay['group_orders'](control=True, keyboard=i) for i in (1, 2, 3))
    if keys != (core / 'formation_key_refs.inc').read_text():
        raise SystemExit('formation key orders differ from WW.EXE')
    path = core / 'formation_case_refs.inc'
    rows = formation_cases()
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('formation limits or edges differ from WW.EXE')
    print('PASS WW.EXE group, Control, keyboard and edge formation orders')


if __name__ == '__main__':
    main()
