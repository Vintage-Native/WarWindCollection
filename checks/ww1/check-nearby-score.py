"""Trace the two 0x492320 returns and the order chosen at 0x494830."""
import argparse
from pathlib import Path
import runpy
import struct
import zlib

here = Path(__file__).resolve().parent
orders = runpy.run_path(str(here / 'check-orders.py'))
overlay, menu, loaded, archive, poke, emit, probe = (
    orders[k] for k in ('overlay', 'menu', 'loaded', 'archive', 'poke', 'emit', 'probe'))
tick = loaded['timer_tick']()
opening = overlay['campaign']['opening_layers'](0, archive.read_bytes(), menu)
opening += menu['bind_archive_module'](2, 0) + poke(0x4b60ee, 1, 2) + poke(0x41af08, 0x53, 1)
opening += menu['pointer'](0x200, (260, 252)) + tick * 2
log = 0x388600
# Replace whole instructions with a jump and replay them before resuming.
for pc, hook, resume, code in (
    (0x49488e, 0x388580, 0x494894, f"""
        mov (%esp),%esi
        mov %esi,{log + 20}
        mov 4(%esp),%esi
        mov %esi,{log + 24}
        xor %esi,%esi
        lea 4(%esp),%ebx
    """),
    (0x4948af, 0x388500, 0x4948b6, f"""
        mov (%esp),%ebx
        mov 4(%esp),%ecx
        mov %ebp,{log}
        mov %ecx,{log + 4}
        mov %eax,{log + 8}
        mov %ebx,{log + 12}
    """),
    (0x4948dc, 0x388540, 0x4948e3, f"""
        # Individual responses nested in assignment skip the score calls.
        cmpl $0,8(%esp)
        jne 1f
        movzbl 0x14(%esp),%edx
        mov %edx,{log + 16}
    1:  xor %edx,%edx
        mov 0x10(%esp),%dx
    """)):
    opening += loaded['startup']['poke_bytes'](hook, probe.assemble(code + f'push ${resume}; ret'))
    opening += poke(pc, 0xe9, 1) + poke(pc + 1, (hook - pc - 5) & 0xffffffff, 4)

car = 0x5044a0 + 124 * 671
ranges = [(car, 29), (0x4e9828, 4), (0x4e9834, 28), (0x5425b8, 0x1a5e)]
for n, slot in ((1, 1), (2, 23), (3, 24), (4, 25), (5, 26), (6, 28), (681, 80)):
    t, u = 0x5044a0 + 124 * n, 0x4ea7a0 + 120 * slot
    ranges.extend(((t, 29), (u, 4), (u + 12, 108)))
sample = ''.join(emit(a, n) for a, n in ranges)
size = sum(n for _, n in ranges)


def capture(actor, sub, owner, action, response=0, cooldown=0, miss=0, mixer=0, error=0, cell=10588):
    body = opening + (f"push ${cell}; mov $1,%eax; mov ${sub},%edx; mov $101,%ebx;"
                      "xor %ecx,%ecx; mov $0x48a684,%esi; call *%esi;\n")
    body += poke(car + 24, owner, 1) + poke(0x4e9828 + 20, action, 1)
    if mixer:
        body += menu['bind_archive_module'](3, 4) + menu['bind_archive_module'](4, 2)
        body += runpy.run_path(str(here / 'effect-device.py'))['device']
        if error:
            body += poke((0x388bf4, 0x388be4, 0x388bf8)[error - 1], (1 << 32) - error, 4)
        # Exclude the seven nearby units from the first strength scan.
        for n in (1, 2, 3, 4, 5, 6, 681):
            body += f"orb $4,{0x5044b0 + 124*n}\n"
        for i in range(1, mixer):
            body += poke(0x4c2960 + 12*i, 0x80020001, 4) + poke(0x4c2964 + 12*i, 0x388b08 + 8*i, 4)
            body += poke(0x388b08 + 8*i, 0x388a00, 4) + poke(0x388b0c + 8*i, 3, 4)
    if response:
        body += poke(0x580a80 + 0x7628, 2, 4)
        body += poke(0x4b6d84, cooldown, 1)
        if miss:
            body += poke(0x4b3c38 + 32 * sub + 12, 255, 1)
        # Contact expiry events. Lookup accepts low and high IDs, but
        # cancellation removes only high IDs and compacts after each erase.
        if 3 <= miss <= 7:
            for n in [(2719,), (2052,), (2719, 2052), (4, 2052), (2052, 2719, 2052)][miss - 3]:
                body += loaded['call'](0x426ef8, n, 160, 31, 0)
        if miss in (2, 8):
            body += poke(0x4ea7a0 + 120 + 30, 0, 1)
        if cell != 10588:
            # Force a miss for both close and distant attacks.
            body += "movzbl 0x4b76b6,%eax; movw $-256,0x4b6d92(,%eax,2)\n"
        if miss == 8:
            # 0x43df30 -> 0x43dc68 -> 0x45ced0 -> 0x45cb6c precedes the shot.
            body += poke(car + 37, 3, 1) + poke(car + 8, 0, 1) + poke(0x4e982a, actor, 2)
            body += f'orb $2,{car + 20}\n' + poke(0x4b4804 + 28 * sub + 26, 10, 1)
            body += "movl $777,-192(%esp); movl $888,-196(%esp)\n"
            body += loaded['call'](0x43df30, car, 671, 0, 0)
        else:
            body += "movl $987,-104(%esp); movl $654,-100(%esp)\n"
            body += loaded['call'](0x45c3cc, 671, actor, response - 1, 0)
    else:
        # Reserve distinguishable pre-existing words for a zero-contributor return.
        body += "movl $17,-40(%esp); movl $31,-44(%esp)\n"
        body += loaded['call'](0x494830, actor, 671, 0, 0)
    snapshot = sample + (emit(0x4c2960, 136) if mixer else '')
    length = size + (136 if mixer else 0)
    body += emit(log, 28) + snapshot + tick + snapshot + emit(loaded['PRESENTED_PIXELS'], 307200)
    if mixer:
        data = loaded['original'](0, render="sequence", variable_pitch=True, scenario=overlay['scenario'],
            ground_click=False, reset_visibility=True, after_click=poke(0x4b6e84, 5, 4),
            after_presentation=body, extra_modules=(archive, probe.app/'Data'/'RES.004', probe.app/'Data'/'RES.002'),
            extra_stubs={**menu["STUBS"], "MapVirtualKeyA": runpy.run_path(str(here/'check-input.py'))["MAP_VIRTUAL_KEY"]})
    else:
        data = overlay['present'](body, archive)
    *values, before, after, frame = struct.unpack(f'<7I{length}s{length}s307200s', data)
    row = [actor, sub, owner, action, response, cooldown, miss, mixer, error, cell, *values, *map(zlib.crc32, (before, after, frame))]
    return '    {' + ', '.join(hex(n) for n in row) + '},\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--generate', action='store_true')
    args = parser.parse_args()
    cases = [(4, sub, 2, 0) for sub in range(6)]
    cases += [(4, 1, 2, action) for action in (1, 4, 0x72)]
    cases += [(4, 1, 1, 0), (4, 1, 0, 0), (2, 1, 2, 0)]
    cases += [(4, 1, 2, 0, 1), (4, 2, 2, 0, 2)]
    cases += [(4, 1, 2, 1, 1), (2, 1, 2, 4, 2), (1, 1, 2, 0x72, 1)]
    cases += [(4, 1, 2, 1, 1, 3), (1, 1, 2, 4, 2, 3)]
    cases += [(4, 1, 2, 1, 2, 0, 1), (1, 1, 2, 1, 2, 0, 1), (4, 1, 2, 1, 2, 0, 2)]
    cases += [(4, 1, 2, 1, 1, 0, 0, slot) for slot in (1, 2, 4, 11)]
    cases += [(4, 1, 2, 1, 2, 0, mode) for mode in range(3, 8)]
    cases += [(n, 1, 2, 1, 2, 0, 8) for n in (4, 2, 1, 681, 5, 6)]
    cases += [(4, 1, 2, 1, 1, 0, 0, 1, error) for error in (1, 2, 3)]
    cases += [(4, 1, 2, 1, 2, 0, 8, 0, 0, x + 192*y)
              for x, y in ((27, 55), (28, 56), (27, 56), (26, 56))]
    rows = ''.join(capture(*case) for case in cases)
    path = here.parents[1] / 'source/ww1/core/nearby_score_refs.inc'
    if args.generate:
        path.write_text(rows)
    elif path.read_text() != rows:
        raise SystemExit('nearby scores differ from WW.EXE')
    print('PASS WW.EXE nearby scores and orders')
