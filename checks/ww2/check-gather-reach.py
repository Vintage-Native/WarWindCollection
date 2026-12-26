"""Record the original waypoint predicate 0x4078d0 for order mode 0x0b (gathering), with the facing it writes.

    python3 check-gather-reach.py [MODE]

MODE (default 0x0b) is the mode argument of 0x4078d0; 0x86 and 0x87 (walking to a search line) are the other
recorded ones. Output movement/original-gather-reach.tsv for 0x0b, else original-gather-reach-MODE.tsv (hex).

For archive index 30 movers 2 (1x1) and 279 (2x2), tail (60, 60) and a category-1/type-57 target in slot 9,
the probe varies: tail occupant (0 or slot 9), +0xb6 (0 or 9), the current cell (dx, dy in -2..2 around the
tail), the head (the current cell or (50, 50)) and the target coordinates +0xe2/+0xe4 (offsets from the tail
in {-2, 0, 1, 3} on each axis, plus (255, 255)). The facing +0xea starts at 9 so a write is visible.
Output movement/original-gather-reach.tsv: one row per call with the inputs, the result and the final +0xea.
"""
import csv
import itertools
import os
import sys
from pathlib import Path

os.environ['QEMU_LEVEL'] = '30'
import qemu_probe as q

entities, cells = 0x5c8d60, 0x72b190
MODE = int(sys.argv[1], 0) if len(sys.argv) > 1 else 0x0b
tail_x = tail_y = 60

def point(x, y):
    return ((y & 0xffff) << 16) | (x & 0xffff)

body, cases = [], []
targets = [(tail_x + a, tail_y + b) for a in (-2, 0, 1, 3) for b in (-2, 0, 1, 3)] + [(255, 255)]
for slot in (2, 279):
    record = entities + 640 * slot
    other = entities + 640 * 9
    for occupied, has_target, dx, dy, head_here, (tx, ty) in itertools.product(
            (False, True), (False, True), (-2, -1, 0, 1, 2), (-2, -1, 0, 1, 2), (False, True), targets):
        x, y = tail_x + dx, tail_y + dy
        hx, hy = (x, y) if head_here else (50, 50)
        for address, value in [
                (0x220000, point(x, y)), (record + 0xd6, 0x220008), (record + 0xda, 0x220010),
                (0x220008, point(hx, hy)), (0x220010, point(tail_x, tail_y)),
                (record + 0xb6, 9 if has_target else 0), (record + 0xe2, point(tx, ty)), (record + 0xea, 9),
                (other, 57), (other + 4, 1), (other + 0x4e, point(tail_x, tail_y)), (other + 0x6a, 0)]:
            body.append(f'movl ${value},{address}\n')
        body.append(f'movw ${9 if occupied else 0},{cells + 6 * (tail_x + 128 * tail_y)}\n'
                    f'pushl ${MODE}\npushl ${slot}\npushl $0x220000\nmovl $0x4078d0,%eax\ncall *%eax\naddl $12,%esp\n'
                    f'outb %al,$0xe9\nmovl {record + 0xea},%eax\noutb %al,$0xe9\n')
        cases.append((slot, x, y, hx, hy, tail_x, tail_y, 9 if occupied else 0, 9 if has_target else 0, tx, ty))

observed = q.run(''.join(body), setup=False, timeout=60)
assert len(observed) == 2 * len(cases), (len(observed), len(cases))
out = Path(__file__).resolve().parent / 'movement' / ('original-gather-reach.tsv' if MODE == 0x0b else f'original-gather-reach-{MODE:x}.tsv')
with out.open('w', newline='') as f:
    w = csv.writer(f, delimiter='\t', lineterminator='\n')
    w.writerow(['slot', 'x', 'y', 'head_x', 'head_y', 'tail_x', 'tail_y', 'tail_occupant', 'target', 'target_x',
                'target_y', 'result', 'facing'])
    for i, case in enumerate(cases):
        w.writerow(case + (observed[2 * i], observed[2 * i + 1]))
print(f'Recorded {len(cases)} original mode-{MODE:#x} reach tests, {sum(observed[0::2])} accepted,',
      f'{sum(1 for v in observed[1::2] if v != 9)} facing writes')
