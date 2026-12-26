"""Record mode 0xf1 (a type-0x53 unit at a 0xfc–0xfe cell) from WARWIND2.EXE, archive entry 18.

Unit 640 (type 0x53, owner 2, 1x1) stands at (76, 54) facing east, next to the level's 0xfc cell (77, 54).
Other 0xfc–0xfe cells within 17 cells are cleared to 0x172 first; each case places its own.

- "a_*" cases run the original unit update 0x432a70 once with an empty path at phase 0, so the stepper's
  empty-path dispatch reaches the arrival 0x42fc60 → 0x431025 (a hook counts the entries).
- "l_*" cases do the same in mode 0x87, whose arrival 0x43036f searches again with 0x409b70(x, y, e, 0xf1).
- "i_*" cases call the idle routine 0x429780(p, e) directly with +8 = 2, so its animation makes +8 = 3 and the
  shared body 0x429b8b runs in mode 0xf1.

Observed: the unit's fields, owner 2's counter 0x8ee3f4 (+0x316 of the player record) and flags, player 0's counter, the status
list, the path request queue, the path, the coarse mask dword of the faced cell's 2x2 block, refresh flags,
notice and the CRT seed. Output movement/original-gather-f1.json.
"""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import struct

os.environ["QEMU_LEVEL"] = "18"
import qemu_probe as q

BASE, UNIT, OWNER = 0x5c8d60, 640, 2
D = [(0, -1), (1, -1), (1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1)]
q.put(0x200400, bytes.fromhex("57 a1e07f2000 85c0 7505 b80000c000 8b4c2408 83c10f 83e1f0 "
                             "8d1408 8915e07f2000 50 89c7 31c0 f3aa 58 5f c3"))
q.put(0x4488d0, b"\xe9" + struct.pack("<i", 0x200400 - 0x4488d5))
q.put(0x448910, b"\xc3")
# Count entries to the arrival dispatcher 0x42fc60 (its first 5 bytes: sub esp,0xc; push ebx; push esi).
q.put(0x200500, bytes.fromhex("ff0500702000") + q.get(0x42fc60, 5) + b"\xe9" + struct.pack("<i", 0x42fc65 - 0x200510))
q.put(0x42fc60, b"\xe9" + struct.pack("<i", 0x200500 - 0x42fc65))
q.put(0x448df0, bytes.fromhex("8b442404 c3"))
q.put(0x46acc0, bytes.fromhex("8b442404 a304702000 8b442408 a308702000 c3"))

level = q.level
def scen(c):
    return struct.unpack_from("<i", level, 8725 + 6 * c)[0]

def call(addr, *args):
    return "".join(f"pushl ${v}\n" for v in reversed(args)) + f"movl ${addr},%eax\ncall *%eax\naddl ${len(args)*4},%esp\n"

def dump(addr, n=4):
    return f"movl ${addr},%esi\nmovl ${n},%ecx\n1: lodsb\noutb %al,$0xe9\nloop 1b\n"

def sample(name):
    e = UNIT
    r = BASE + 640 * e
    x, y = struct.unpack("<hh", q.get(r + 0x4e, 4))
    packed = x + (y << 16)
    f = 2
    # "l_*" cases: mode 0x87 (walking to a search line, 0x43036f), arriving like "a_*" with the same geometry.
    arrive = name.startswith("a_") or name.startswith("l_")
    kind = name[2:]
    terrain = {}
    for cy in range(max(0, y - 17), min(128, y + 18)):
        for cx in range(max(0, x - 17), min(128, x + 18)):
            if 0xfc <= scen(cx + 128 * cy) < 0xff: terrain[cx + 128 * cy] = 0x172
    def put(cx, cy, v=0xfc): terrain[cx + 128 * cy] = v
    side = {"left": -1, "right": 1, "behind": 4}
    if kind in side: put(x + D[(f + side[kind]) & 7][0], y + D[(f + side[kind]) & 7][1], 0xfd)
    elif kind in ("none", "far3", "far6", "on"): pass
    else: put(x + 1, y, 0xfe if kind == "fe" else 0xfc)
    if kind == "far3": put(x + 1, y + 4)
    if kind == "far6": put(x + 2, y + 7)
    if kind == "on": put(x, y)
    if kind == "mask": put(x + 1, y + 1, 4)            # a mode-0x0b resource in the faced cell's 2x2 block
    expired = not arrive and kind not in ("waiting", "no_timer", "not3", "tail")
    fields = [(e, 8, 3 if arrive else 0 if kind == "not3" else 2), (e, 12, 0), (e, 0x56, 2 if arrive else 0),
              (e, 0x13a, 0x87 if name.startswith("l_") else 0xf1), (e, 0x14e, 0x80 | (0x20000 if kind == "flag20000" else 0)),
              (e, 0x17e, 5 if kind == "s5" else 0), (e, 0xb6, 0), (e, 0xea, f), (e, 0xe2, packed + 1),
              (e, 0xde, (x - 5) + ((y - 5) << 16) if kind == "spot_set" else 0x800080), (e, 0x178, 0),
              (e, 0x5a, 8 if expired else 0)]
    if kind == "type": fields.append((e, 0, 17))
    if kind == "owner0": fields.append((e, 0x4a, 0))
    for j in range(4): fields.append((e, 0xba + 4 * j, 0))
    counter = {"wrap": 0x7ffffffc}.get(kind, 100)
    # Player 0's counter shows that an unowned unit writes nothing.
    player = [(OWNER, 0x316, counter), (OWNER, 0x32e, 0x40000000 if kind == "halve" else 0), (OWNER, 0x392, 0), (0, 0x316, 100)]
    status = [(e, 90, 90, 3)] if kind in ("status", "waiting") else []
    tail = kind == "tail"
    body = call(0x465cb0)
    for u, off, v in fields: body += f"movl ${v & 0xffffffff},{BASE + 640 * u + off}\n"
    for cell, word in terrain.items(): body += f"movl ${word},{0x72b192 + 6 * cell}\n"
    for o, off, v in player: body += f"movl ${v},{0x8ee0de + 1762 * o + off}\n"
    body += f"movl ${len(status)},0x4b7df0\n"
    for k, (u, t, c, kd) in enumerate(status):
        a = 0x716080 + 24 * (k + 1)
        body += f"movl ${u},{a}\nmovl ${t},{a + 8}\nmovl ${c},{a + 12}\nmovl ${kd},{a + 16}\n"
    if tail:
        body += f"movl ${(x + 3) + (y << 16)},0x207200\nmovl $0,0x207204\nmovl $0x207200,{r + 0xd6}\nmovl $0x207200,{r + 0xda}\n"
    body += f"movb ${1 if kind == 'fast' else 0},0x4c5fa8\n"
    body += "movl $0,0x4c5e7c\nmovl $99,0x4d0f58\nmovl $1,0x5c44bc\nmovl $0,0x207000\nmovl $0,0x207004\nmovl $0,0x207008\n"
    body += call(0x432a70, r, e) if arrive else call(0x429780, r, e)
    observed = [(e, o) for o in (0, 8, 12, 0x4a, 0x4e, 0x56, 0x5a, 0xb6, 0xba, 0xde, 0xe2, 0xea, 0x13a, 0x14e, 0x178, 0x17e)]
    body += "".join(dump(BASE + 640 * u + off) for u, off in observed)
    body += "".join(dump(0x8ee0de + 1762 * o + off) for o, off, _ in player)
    tx, ty = x + D[f][0], y + D[f][1]
    cx, cy = tx >> 1, ty >> 1
    body += dump(0x4df590 + 4 * (cx // 32 + 2 * cy)) + dump(0x4c5e7c) + dump(0x4d0f58) + dump(0x207000, 12)
    def dump_list(head, size):
        return (f"movl {head},%edx\n2: test %edx,%edx\njz 3f\nmov %edx,%esi\nmov ${size},%ecx\n"
                f"1: lodsb\noutb %al,$0xe9\nloop 1b\nmov {size}(%edx),%edx\njmp 2b\n3:\n")
    status_dump = dump(0x4b7df0) + ("movl $1,%ebx\n5: cmpl 0x4b7df0,%ebx\njg 6f\nimull $24,%ebx,%edx\naddl $0x716080,%edx\n"
        + "".join(f"movl {o}(%edx),%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\nshrl $16,%eax\noutb %al,$0xe9\nmovb %ah,%al\noutb %al,$0xe9\n" for o in (0, 8, 0xc, 0x10))
        + "incl %ebx\njmp 5b\n6:\n")
    body += status_dump + dump_list(0x562e64, 28) + "movb $0xff,%al\n" + "outb %al,$0xe9\n" * 4 + dump_list(r + 0xd6, 4)
    data = q.run(body, timeout=120)
    n = len(observed) + len(player)
    vals = struct.unpack_from(f"<{n}i I iI iii", data)
    mask, dirty, seed, hits, msg, duration = vals[n:]
    pos = 4 * n + 24
    count = struct.unpack_from("<i", data, pos)[0]; pos += 4
    rows = [list(struct.unpack_from("<4i", data, pos + 16 * k)) for k in range(count)]; pos += 16 * count
    queue = []
    while struct.unpack_from("<i", data, pos)[0] != -1:
        queue.append(list(struct.unpack_from("<7i", data, pos))); pos += 28
    pos += 4
    return dict(name=name, entity=e, arrive=arrive, fields=fields, terrain=list(terrain.items()), player=player,
                status0=status, tail=[(x + 3, y)] if tail else [], faced=[tx, ty],
                expected=[[u, o, v] for (u, o), v in zip(observed, vals)],
                expectedPlayer=[[u, o, v] for (u, o, _), v in zip(player, vals[len(observed):])],
                mask=mask, dirty=dirty, seed=seed, arrivals=hits, notice=[msg, duration], status=rows, queue=queue,
                path=list(struct.iter_unpack("<hh", data[pos:])))

arrivals = ("ahead", "fe", "left", "right", "behind", "spot_set", "owner0", "wrap", "status", "none", "far3", "far6", "on")
idles = ("ahead", "fe", "left", "behind", "fast", "halve", "flag20000", "none", "far3", "mask", "owner0", "type",
         "waiting", "no_timer", "not3", "tail", "s5")
names = [f"a_{k}" for k in arrivals] + [f"i_{k}" for k in idles] + [f"l_{k}" for k in ("ahead", "left", "none", "far3", "far6", "on")]
with ThreadPoolExecutor(max_workers=4) as pool:
    cases = list(pool.map(sample, names))
(Path(__file__).parent / "movement" / "original-gather-f1.json").write_text(json.dumps(cases, separators=(",", ":")) + "\n")
for c in cases:
    v = {o: val for u, o, val in c["expected"]}
    print(c["name"], "arrivals", c["arrivals"], "mode", hex(v[0x13a] & 0xffffffff), "+ea", v[0xea], "+de", hex(v[0xde] & 0xffffffff),
          "counter", hex(c["expectedPlayer"][0][2] & 0xffffffff), "status", c["status"], "mask", hex(c["mask"]),
          "seed", c["seed"], "q", len(c["queue"]), "path", c["path"][:2])
