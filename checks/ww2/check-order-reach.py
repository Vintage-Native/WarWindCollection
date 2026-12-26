"""Record the original waypoint predicate for boarding, cargo and simple arrival orders.

Original 0x4078d0 results. The tab-delimited header names every independently varied
field. The interior cases use archive index 30 movers and a category 1/type 57
target at slot 9. The tail (60,60) can have raw occupant 9 even when the
target coordinates do not cover it. The edge cases use a two-record chain.
The mover record's x/y need not change; the original takes cur as a separate argument.
"""
import csv
import itertools
import os
from pathlib import Path

os.environ['QEMU_LEVEL'] = '30'
import qemu_probe as q

entities = 0x5c8d60
cells = 0x72b190
target_slot = 9
tail_x = tail_y = 60

def dword(address, value):
    return f'movl ${value},{address}\n'

def point(x, y):
    return (y << 16) | x

body = []
cases = []
for slot in (2, 279):
    record = entities + 640 * slot
    for mode, occupied, has_target, target_at_tail, dx, dy, head_here in itertools.product(
            (10, 12, 0x81, 0x82, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x60), (False, True), (False, True), (False, True),
            (-2, -1, 0, 1, 2), (-2, 0, 2), (False, True)):
        x, y = tail_x + dx, tail_y + dy
        hx, hy = (x, y) if head_here else (50, 50)
        tx, ty = (tail_x, tail_y) if target_at_tail else (95, 95)
        occupant = target_slot if occupied else 0
        target = target_slot if has_target else 0
        other = entities + 640 * target_slot
        for address, value in [
                (0x220000, point(x, y)), (record + 0xd6, 0x220008),
                (record + 0xda, 0x220010), (0x220008, point(hx, hy)),
                (0x220010, point(tail_x, tail_y)), (record + 0xb6, target),
                (other, 57), (other + 4, 1), (other + 0x4e, point(tx, ty)),
                (other + 0x6a, 0)]:
            body.append(dword(address, value))
        body.append(f'movw ${occupant},{cells + 6 * (tail_x + 128 * tail_y)}\n'
                    f'pushl ${mode}\npushl ${slot}\npushl $0x220000\n'
                    'movl $0x4078d0,%eax\ncall *%eax\naddl $12,%esp\noutb %al,$0xe9\n')
        cases.append((slot, mode, x, y, hx, hy, tail_x, tail_y, occupant, target, tx, ty, 1, 57, 0))

# At the east map edge, chain slot 8 in front of slot 9. Slot 8 is a single-cell
# object anchored one column west, so its link at +0x1f2 leads to the tested slot.
for category, unit_type, offset, target in itertools.product(
        range(1, 8), (0, 57), (0, 1, 2), (9, -1)):
    if category == 3 and unit_type == 57:
        unit_type = 1
    x, y = 127, 60
    tx, ty = x-offset, y
    record = entities + 640 * 2
    other = entities + 640 * 9
    first = entities + 640 * 8
    for address, value in [
            (0x220000, point(x, y)), (0x220008, point(50, 50)),
            (0x220010, point(x, y)), (record + 0xb6, target),
            (other, unit_type), (other + 4, category), (other + 0x4e, point(tx, ty)),
            (other + 0x56, 0x20), (first + 4, 6), (first + 0x4e, point(x-1, y)),
            (first + 0x1f2, 9)]:
        body.append(dword(address, value))
    # Isolate the edge neighborhood from archive occupants for wildcard requests.
    for cy in (y-1, y, y+1):
        for cx in (126, 127):
            body.append(f'movw ${8 if (cx, cy) == (x, y) else 0},{cells+6*(cx+128*cy)}\n')
    body.append('pushl $130\npushl $2\npushl $0x220000\n'
                'movl $0x4078d0,%eax\ncall *%eax\naddl $12,%esp\noutb %al,$0xe9\n')
    cases.append((2, 130, x, y, 50, 50, x, y, 8, target, tx, ty, category, unit_type, 1))

observed = q.run(''.join(body), setup=False, timeout=20)
if len(observed) != len(cases):
    raise RuntimeError(f'{len(observed)} output bytes for {len(cases)} cases')
out = Path(__file__).resolve().parent / "movement/original-order-reach.tsv"
with out.open("w", newline="") as output:
    writer = csv.writer(output, delimiter='\t', lineterminator='\n')
    writer.writerow('slot mode curX curY headX headY tailX tailY occupant target targetX targetY category type chained reached'.split())
    for case, result in zip(cases, observed):
        writer.writerow((*case, result))
print(f"Recorded {len(cases)} original waypoint reach tests")
