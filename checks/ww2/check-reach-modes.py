"""Record the original waypoint predicate 0x4078d0 for one mode of every table entry, with its facing writes.

Archive index 30, mover slot 2 (movement class 1) and 279 (class 2). For each mode, occupied or free tail
(60,60), a target (slot 9, type 57, category 1 at the tail) or none, the head on the unit's cell or at (50,50),
and the unit's cell over the 7 x 7 offsets around the tail, the guest seeds +0xea with 9 and +0x62 with the
cell (61,58), calls 0x4078d0(cur, slot, mode) and writes the result byte and +0xea. Mode 0x0b / 0xf1 are left
out (their 0x407b2a branch is covered by check-gather-*.py).

Output: movement/original-reach-modes.tsv (slot, mode, x, y, head x, head y, occupant, target, result, facing).
"""
import itertools
import os
from pathlib import Path

os.environ['QEMU_LEVEL'] = '30'
import qemu_probe as q

entities, cells, target_slot, tail_x, tail_y = 0x5c8d60, 0x72b190, 9, 60, 60
MODES = (0x0c, 0x0e, 0x22, 0x50, 0x51, 0x52, 0x59, 0x5a, 0x5d, 0x61, 0xee, 0xe7, 0xb0, 0xe6, 0x86, 0x01, 0x72, 0x82)


def dword(address, value):
    return f'movl ${value & 0xffffffff},{address}\n'


def point(x, y):
    return (y << 16) | x


body, cases = [], []
for slot in (2, 279):
    record = entities + 640 * slot
    for mode, occupied, has_target, head_here, dx, dy in itertools.product(
            MODES, (False, True), (False, True), (False, True), range(-3, 4), range(-3, 4)):
        x, y = tail_x + dx, tail_y + dy
        hx, hy = (x, y) if head_here else (50, 50)
        occupant = target_slot if occupied else 0
        target = target_slot if has_target else 0
        other = entities + 640 * target_slot
        text = ''
        for address, value in [
                (0x220000, point(x, y)), (record + 0xd6, 0x220008), (record + 0xda, 0x220010),
                (0x220008, point(hx, hy)), (0x220010, point(tail_x, tail_y)), (record + 0xb6, target),
                (record + 0xea, 9), (record + 0x62, 58 * 128 + 61),
                (other, 57), (other + 4, 1), (other + 0x4e, point(tail_x, tail_y)), (other + 0x6a, 0)]:
            text += dword(address, value)
        body.append(text + f'movw ${occupant},{cells + 6 * (tail_x + 128 * tail_y)}\n'
                    f'pushl ${mode}\npushl ${slot}\npushl $0x220000\n'
                    'movl $0x4078d0,%eax\ncall *%eax\naddl $12,%esp\noutb %al,$0xe9\n'
                    f'movl {record + 0xea},%eax\noutb %al,$0xe9\n')
        cases.append((slot, mode, x, y, hx, hy, occupant, target))

# One guest run per (slot, mode): 392 cases each.
chunk = 2 * 2 * 2 * 49
data = b''.join(q.run(''.join(body[i:i + chunk]), timeout=600) for i in range(0, len(cases), chunk))
assert len(data) == 2 * len(cases), (len(data), len(cases))
out = Path(__file__).resolve().parent / 'movement' / 'original-reach-modes.tsv'
with out.open('w') as f:
    f.write('slot\tmode\tx\ty\thx\thy\toccupant\ttarget\tresult\tfacing\n')
    for k, case in enumerate(cases):
        f.write('\t'.join(map(str, case + (data[2 * k], data[2 * k + 1]))) + '\n')
print(len(cases), 'cases;', sum(data[2 * k] for k in range(len(cases))), 'reached;',
      sum(data[2 * k + 1] != 9 for k in range(len(cases))), 'facing writes')
