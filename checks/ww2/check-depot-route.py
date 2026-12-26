"""Record the depot routing 0x4352b0(e, t) from WARWIND2.EXE, archive entry 30.

Mover 2 (1x1) or 279 (2x2) gets a 3x3 type-9 depot (entity 180) six cells away on each of the eight sides.
Variant 0 leaves the edge cells free, variant 1 blocks the first candidate with scenery 36 (impassable), and
variants 2–4 also block the cells of the first one to three row/column scans, so later tries are used;
variant 5 blocks the candidate and only the first cell of the first scan (shared with the second scan on
several sides, so the scan order shows). The probe calls
0x4352b0 directly and dumps the mover's +0xb6, +0xe2, +0x13a, +0x14e, +0x56, path and the request queue.
Output movement/original-depot-route.json.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "30"
import qemu_probe as q

BASE, DEPOT = 0x5c8d60, 180
D = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                             "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9"+struct.pack("<i", 0x200400-0x4488d5))
q.put(0x448910, b"\xc3")
W = H = 3
# Candidate and scan tries per direction d from the depot's centre to the worker: (dx, dy)
# of the candidate from the depot's top-left, and the tries as (row?, step, side).
TRIES = {0: ((0, -1), [(True, 1, 0), (False, 0, 1), (False, 1, 1), (True, 1, 1)]),
         1: ((W, -1), [(True, -1, 0), (False, 1, 1), (False, 1, 0), (True, -1, 1)]),
         2: ((W, 0), [(False, -1, 1), (True, -1, 1), (True, -1, 0), (False, -1, 0)]),
         3: ((W, H), [(True, -1, 1), (False, -1, 1), (False, -1, 0), (True, -1, 0)]),
         4: ((0, H), [(False, 1, 1), (True, -1, 0), (False, -1, 1), (True, 1, 0)]),
         5: ((-1, H), [(True, 1, 1), (False, -1, 0), (True, 1, 0), (False, -1, 1)]),
         6: ((-1, 0), [(False, 1, 0), (True, 1, 0), (False, 1, 1), (True, 1, 1)]),
         7: ((-1, -1), [(True, 1, 0), (False, 1, 0), (False, 1, 1), (True, 1, 1)])}

def scan_cells(bx, by, row, step, side):
    cx, cy = bx + W // 2, by + H // 2
    line = (cy if row else cx) + (2 if side else -3)
    base = cx if row else cy
    rng = range(base - 3, base + 2) if step == 1 else range(base + 2, base - 3, -1)
    return [(v, line) if row else (line, v) for v in rng]

def call(addr,*args):
    return "".join(f"pushl ${v}\n" for v in reversed(args))+f"movl ${addr},%eax\ncall *%eax\naddl ${len(args)*4},%esp\n"

def dump(addr,n=4):
    return f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(case):
    entity, side_d, variant = case
    r = BASE + 640 * entity
    x, y = struct.unpack("<hh", q.get(r + 0x4e, 4))
    owner = struct.unpack("<i", q.get(r + 0x4a, 4))[0]
    bx, by = x + 6 * D[side_d][0] - 1, y + 6 * D[side_d][1] - 1
    # The table is keyed by the direction from the depot's centre to the worker, opposite to the side.
    # Variant v blocks the candidate (v >= 1) and the cells of the first v - 1 tries.
    (cdx, cdy), tries = TRIES[(side_d + 4) & 7]
    terrain = {}
    if variant >= 1: terrain[(bx + cdx) + 128 * (by + cdy)] = 36
    if variant == 5 and tries[0][1] in (1, -1):
        cx, cy = scan_cells(bx, by, *tries[0])[0]
        terrain[cx + 128 * cy] = 36
    for t in tries[:max(0, variant - 1)] if variant < 5 else []:
        if t[1] in (1, -1):
            for cx, cy in scan_cells(bx, by, *t):
                if 0 <= cx < 128 and 0 <= cy < 128: terrain[cx + 128 * cy] = 36
    fields = [(entity, 8, 0), (entity, 12, 0), (entity, 0x56, 0), (entity, 0x13a, 11), (entity, 0x14e, 0x20080),
              (entity, 0xb6, 0), (DEPOT, 0, 9), (DEPOT, 4, 3), (DEPOT, 0x4a, owner),
              (DEPOT, 0x4e, (bx & 0xffff) + (by << 16)), (DEPOT, 0xca, 100), (DEPOT, 0x56, 0), (DEPOT, 0x1ee, 0)]
    body = call(0x465cb0)
    for u, off, v in fields: body += f"movl ${v},{BASE + 640 * u + off}\n"
    for cell, word in terrain.items(): body += f"movw ${word},{0x72b192 + 6 * cell}\n"
    body += call(0x4352b0, entity, DEPOT)
    observed = [(entity, o) for o in (0x56, 0xb6, 0xe2, 0xea, 0x13a, 0x14e, 0xc)]
    body += "".join(dump(BASE + 640 * u + off) for u, off in observed)
    def dump_list(head, size):
        return (f"movl {head},%edx\n2: test %edx,%edx\njz 3f\nmov %edx,%esi\nmov ${size},%ecx\n"
                f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmov {size}(%edx),%edx\njmp 2b\n3:\n")
    body += dump_list(0x562e64, 28) + "movb $0xff,%al\n" + "outb %al,$0xe9\n" * 4 + dump_list(r + 0xd6, 4)
    data = q.run(body, timeout=120)
    vals = struct.unpack_from(f"<{len(observed)}i", data)
    pos = 4 * len(observed)
    queue = []
    while struct.unpack_from("<i", data, pos)[0] != -1:
        queue.append(list(struct.unpack_from("<7i", data, pos))); pos += 28
    pos += 4
    return dict(entity=entity, side=side_d, variant=variant, fields=fields, terrain=list(terrain.items()),
                expected=[[u, o, v] for (u, o), v in zip(observed, vals)], queue=queue,
                path=list(struct.iter_unpack("<hh", data[pos:])))

cases = [(e, d, v) for e in (2, 279) for d in range(8) for v in range(6)]
with ThreadPoolExecutor(max_workers=4) as pool:
    cases = list(pool.map(sample, cases))
(Path(__file__).parent / "movement" / "original-depot-route.json").write_text(json.dumps(cases, separators=(",", ":")) + "\n")
targets = {(c["entity"], c["side"], c["variant"]): [v for u, o, v in c["expected"] if o == 0xe2][0] for c in cases}
print(f"Recorded {len(cases)} original depot routes;", "distinct targets per side:",
      [len({targets[(e, d, v)] for v in range(6)}) for e in (2, 279) for d in range(8)])
