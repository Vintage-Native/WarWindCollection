"""Damage dispatch, level 1 bridge destruction level 64 kind 8 removal and level 3 house destruction."""
from pathlib import Path
import runpy
import struct
import sys
import zlib

here = Path(__file__).resolve().parent
combat = runpy.run_path(str(here / 'check-combat.py'))
loaded, overlay, poke, emit = (combat[k] for k in ('loaded', 'overlay', 'poke', 'emit'))
bridge = 0x5044a0 + 124 * 39
actor = 0x5044a0 + 124
unit = 0x4ea7a0 + 120
ranges = [(actor, 25), (unit, 4), (unit + 12, 108), (bridge, 124),
          (0x5044a0 + 124 * 264, 27), (0x5425b8, 0x1a5e)]


def capture(body, ranges, level, count):
    sample = ''.join(emit(a, n) for a, n in ranges)
    for addr, length in ((0x57a990, 0x4800), (0x4f1f28, 0x12000), (loaded['PRESENTED_PIXELS'], 307200)):
        sample += f"mov $-1,%eax; mov ${addr},%esi; mov ${length},%ecx; mov ${combat['crc']},%ebx; call *%ebx\n" + combat['output']

    body += combat['tick'] + "xor %eax,%eax; call snapshot_hit; jmp done_hit\n"
    body += "snapshot_hit: pushal; mov %eax,0x388680\n" + emit(0x388680, 4) + sample + "popal; ret\ndone_hit:\n"
    data = overlay['present'](body, combat['archive'], level=level)
    rows = []
    for result, state, maps, cells, frame in struct.iter_unpack(f"<I{sum(n for _, n in ranges)}sIII", data):
        rows.append('    {' + ', '.join(hex(v) for v in (result, zlib.crc32(state), maps, cells, frame)) + '},\n')
    assert len(rows) == count
    return rows


levels = [s for s in loaded['startup']['scenarios'](all_campaign=True) if not s[3]]
body = combat['layers'] + "xor %eax,%eax; call snapshot_hit\n"
# Change only the dispatch bytes for ignored cases. Restore before damage.
for tag in (0x118, 0x11a, 0x11b, 0x700, 0x809, 0x900, 0x400):
    body += poke(bridge, tag, 2)
    body += loaded['call'](0x45aa4c, 1, 39, 0xffff, 0) + "call snapshot_hit\n"
for victim, damage in ((264, 1), (39, 49)):
    body += loaded['call'](0x45aa4c, 1, victim, -damage & 65535, 0) + "call snapshot_hit\n"
rows = capture(body, ranges, levels[0], 11)

assert levels[18][2] == 64
menu = combat['menu']
body = overlay['campaign']['opening_layers'](1, combat['archive'].read_bytes(), menu)
body += menu['bind_archive_module'](2, 0) + menu['pointer'](0x200, (260, 252)) + combat['tick'] * 2
ranges = [(0x4b274c, 2), (0x4b264c, 1), (0x5425b8, 0x1a5e)]
for n, slot in ((23, 1), (24, 2), (253, 16), (263, 54)):
    t, u = 0x5044a0 + 124 * n, 0x4ea7a0 + 120 * slot
    ranges.extend(((t, 25), (t + 37, 1), (t + 59, 20), (u, 4), (u + 12, 108)))
body += "xor %eax,%eax; call snapshot_hit\n"
for victim, damage in ((253, 1), (253, 79), (263, 1), (263, 81)):
    if damage == 1:
        body += poke(0x4b274c, victim, 2) + poke(0x4b264c, 0, 1)
    if damage == 81:
        # A matching subtype-zero order must survive the skipped 0x438cb8 scan.
        body += poke(0x5044a0 + 124 * 24, 0, 1)
        for slot in (2, 54):
            body += poke(0x4ea7a0 + 120 * slot + 2, 91, 2)
        body += poke(0x4ea7a0 + 240 + 21, 1, 1) + poke(0x4ea7a0 + 240 + 36, 16, 1)
    body += loaded['call'](0x45aa4c, 23, victim, -damage & 65535, 0) + "call snapshot_hit\n"
body += poke(0x5044a0 + 124 * 24, 26, 1)
rows += capture(body, ranges, levels[18], 6)
assert levels[2][2] == 3
house = 0x5044a0 + 124 * 702
occupant = 0x5044a0 + 124 * 728
ranges = [(0x4b274c, 2), (0x4b264c, 1), (0x5425b8, 0x1a5e),
          (house, 29), (house + 59, 20), (0x503f28 + 7 * 16, 7),
          (occupant, 25), (occupant + 59, 20), (0x4ea7a0 + 120 * 53, 4),
          (0x4ea7a0 + 120 * 53 + 12, 108), (0x54412c + 257 * 4, 192),
          (0x5044a0, 25), (0x4ea7a0, 120)]
for protected, edge in ((True, 0), (False, 0), (False, 139), (False, 140)):
    body = combat['layers'] + "xor %eax,%eax; call snapshot_hit\n"
    body += loaded['call'](0x45aa4c, 17, 702, 0xffff, 0) + "call snapshot_hit\n"
    body += poke(0x4b274c, 728, 2)
    if edge:
        # The scan includes (x + width, y + height), but stops there.
        body += loaded['call'](0x4253ec, 728, 137, 126, 0)
        body += poke(occupant + 4, edge | (129 << 16), 4)
        body += loaded['call'](0x425210, 728, edge, 129, 0)
    if not protected:
        body += f"andb $0x7f,{occupant + 16}\n"
    body += loaded['call'](0x45aa4c, 17, 702, 0xfc18, 0) + "call snapshot_hit\n"
    rows += capture(body, ranges, levels[2], 4)
path = here.parents[1] / 'source/ww1/core/combat_target_refs.inc'
if sys.argv[1:] == ['--generate']:
    path.write_text(''.join(rows))
elif path.read_text() != ''.join(rows):
    raise SystemExit('combat targets differ')
print('33 combat target snapshots matched WW.EXE')
